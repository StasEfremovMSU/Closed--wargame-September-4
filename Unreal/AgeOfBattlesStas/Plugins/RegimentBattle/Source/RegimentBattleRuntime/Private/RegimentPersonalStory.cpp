#include "RegimentBattleReport.h"
#include "RegimentHeroism.h"
#include "Algo/MaxElement.h"
#include "RegimentBattlePlayback.h"
#include "RegimentMagicLabels.h"
#include "RegimentMissionIndividuals.h"
#include <algorithm>

THIRD_PARTY_INCLUDES_START
#include "battle/Control.h"
#include "battle/Magic.h"
#include "battle/MagicCircle.h"
#include "battle/Officers.h"
#include "battle/PersonalContribution.h"
#include "battle/Terrain.h"
#include "battle/World.h"
THIRD_PARTY_INCLUDES_END

#define LOCTEXT_NAMESPACE "RegimentPersonalStory"

namespace
{
using EMoment = ERegimentPersonalMoment;
using EObjective = ERegimentPersonalObjective;
constexpr int32 EpisodeLimit = 3;

FText FigureRole(const battle::World& World, const battle::UnitState& Unit, const battle::RegimentState* Regiment,
    const battle::OfficerSpec* Officer)
{
    using battle::MonsterKind;
    switch (battle::EffectiveMonsterKind(Unit))
    {
    case MonsterKind::Dragon:
        return Unit.dragon_body_wound_limit == 4 ? LOCTEXT("FireDragon", "Огненный дракон")
                                                : LOCTEXT("IceDragon", "Ледяной дракон");
    case MonsterKind::Troll: return LOCTEXT("Troll", "Тролль");
    case MonsterKind::SiegeLizard: return LOCTEXT("SiegeLizard", "Осадный ящер");
    default: break;
    }

    if (Officer)
    {
        if (Officer->magic_school != battle::MagicSchool::None)
        {
            if (Officer->magic_school == battle::MagicSchool::Time)
                return LOCTEXT("TimeSorceress", "Волшебница времени");
            if (Officer->magic_school == battle::MagicSchool::Grave)
                return Regiment && Regiment->requires_undead_leadership && battle::Commander(World, Regiment->id) == Officer->id
                    ? LOCTEXT("NecromancerCommander", "Некромант · командир полка") : LOCTEXT("Necromancer", "Некромант");
            return LOCTEXT("Mage", "Маг");
        }
        if (World.command_state)
        {
            const auto& Nodes = World.command_state->hierarchy.nodes;
            if (const auto Node = std::ranges::find(Nodes, Officer->id, &battle::command::CommandNode::commander);
                Node != Nodes.end())
            {
                using battle::command::Level;
                switch (Node->level)
                {
                case Level::Army: return LOCTEXT("Army", "Генерал армии");
                case Level::Part: return LOCTEXT("Part", "Командир соединения");
                case Level::Group: return LOCTEXT("Group", "Командир группы");
                case Level::Regiment: return LOCTEXT("Regiment", "Командир полка");
                }
            }
        }
        switch (Officer->role)
        {
        case 1:
        case 2:
            if (Regiment && battle::Commander(World, Regiment->id) == Officer->id)
                return LOCTEXT("LegacyRegiment", "Командир полка");
            break;
        case 3: return LOCTEXT("StandardBearer", "Знаменосец");
        case 4: return LOCTEXT("Musician", "Музыкант");
        case battle::command::ArmyStaffOfficerRole: return LOCTEXT("ArmyStaff", "Офицер штаба");
        }
        if (!IsMissionIndividualId(Unit.id))
            return LOCTEXT("Officer", "Офицер");
    }
    if (IsMissionIndividualId(Unit.id))
        return LOCTEXT("Hero", "Герой");
    if (Regiment && Regiment->autonomous_single_figure && !Regiment->flight_capable)
        return LOCTEXT("Berserker", "Берсерк");
    return LOCTEXT("Figure", "Боец");
}

void Remember(FRegimentPersonalCard& Card, EMoment Kind, battle::Tick Tick, battle::RegimentId Regiment = {},
    const battle::BattleEvent* Deed = nullptr)
{
    const FRegimentPersonalEpisode Episode{Kind, Tick, Regiment, Deed ? RegimentHeroism::Message(*Deed) : FText::GetEmpty(),
        Deed ? Deed->deed : battle::HeroicDeed::None};
    if (auto* Existing = Card.Episodes.FindByPredicate([&](const auto& Entry)
        { return Entry.Kind == Kind && Entry.Deed == Episode.Deed; }))
    {
        if (Kind == EMoment::Death)
            *Existing = Episode;
    }
    else if (Card.Episodes.Num() < EpisodeLimit)
        Card.Episodes.Add(Episode);
    else
    {
        auto* Lowest = Algo::MaxElementBy(Card.Episodes, &FRegimentPersonalEpisode::Kind);
        if (Lowest && Kind < Lowest->Kind)
            *Lowest = Episode;
    }
}

FText EpisodeText(EMoment Kind, const FText& Regiment, EObjective Objective)
{
    switch (Kind)
    {
    case EMoment::Heroism: return {}; // Already localized with the original effect and amount.
    case EMoment::Death: return LOCTEXT("DeathMoment", "Персонаж пал в бою.");
    case EMoment::PanicAverted:
        return Regiment.IsEmpty() ? LOCTEXT("PanicMoment", "Ваше вмешательство предотвратило панику.")
            : FText::Format(LOCTEXT("RegimentPanicMoment", "«{0}»: ваше вмешательство предотвратило панику."), Regiment);
    case EMoment::StandardRecovered:
        return Regiment.IsEmpty() ? LOCTEXT("RecoveredMoment", "Возвращено союзное знамя.")
            : FText::Format(LOCTEXT("RegimentRecoveredMoment", "Возвращено знамя полка «{0}»."), Regiment);
    case EMoment::StandardCaptured:
        return Regiment.IsEmpty() ? LOCTEXT("CapturedMoment", "Захвачено вражеское знамя.")
            : FText::Format(LOCTEXT("RegimentCapturedMoment", "Захвачено знамя полка «{0}»."), Regiment);
    case EMoment::ObjectiveHeld: return Objective == EObjective::Crest
        ? LOCTEXT("CrestMoment", "Вы на гребне, высота под контролем вашей стороны.")
        : LOCTEXT("CrossingMoment", "Вы удерживаете переправу без противника в зоне.");
    case EMoment::Rally:
        return Regiment.IsEmpty() ? LOCTEXT("RallyMoment", "Полк под вашим командованием восстановил строй.")
            : FText::Format(LOCTEXT("RegimentRallyMoment", "«{0}»: полк под вашим командованием восстановил строй."), Regiment);
    case EMoment::EnemyDefeated: return LOCTEXT("EnemyDefeatedMoment", "Лично повержен противник.");
    case EMoment::Spell: return LOCTEXT("SpellMoment", "Ваше заклинание сработало.");
    case EMoment::Order:
        return Regiment.IsEmpty() ? LOCTEXT("OrderMoment", "Полк принял ваш голосовой приказ.")
            : FText::Format(LOCTEXT("RegimentOrderMoment", "«{0}»: полк принял ваш голосовой приказ."), Regiment);
    case EMoment::Parry: return LOCTEXT("ParryMoment", "Вы отразили удар противника.");
    }
    return {};
}

bool InCrossing(const battle::Vec3& Position, const FRegimentPersonalZone& Zone)
{
    return FMath::Abs(Position.x) <= Zone.BankX && FMath::Abs(Position.y - Zone.Y) <= Zone.HalfWidth;
}

bool IsOnFooting(const battle::World& World, const battle::UnitState& Unit)
{
    const auto* Regiment = battle::FindRegiment(World, Unit.regiment);
    return !Unit.time_skiff && !Unit.jump_started_tick &&
        (!Regiment || !Regiment->flight_capable || Regiment->flight_altitude == battle::FlightAltitude::Ground);
}
}

FRegimentBattleReportAccumulator::FCharacterIdentity FRegimentBattleReportAccumulator::DescribeCharacter(
    const battle::World& World, const battle::UnitState& Unit)
{
    const auto Officer = std::ranges::find(World.officers, Unit.id, &battle::OfficerSpec::unit);
    FText Name = Unit.name.empty() ? FText::GetEmpty() : FText::AsCultureInvariant(UTF8_TO_TCHAR(Unit.name.c_str()));
    if (Officer != World.officers.end() && Officer->magic_circle)
    {
        const auto Roster = battle::MagicCircleRoster(World, Unit.id);
        if (!Roster.empty() && !battle::MagicCircleHasCasualties(World, Roster))
        {
            const FText Role = Name.IsEmpty() ? LOCTEXT("Circle", "Магический отряд")
                : FText::Format(LOCTEXT("CircleMember", "Магический отряд · {0}"), Name);
            return {Unit.regiment, RegimentMagicLabels::MagicCircleName(Officer->magic_school), Role};
        }
        if (!Roster.empty() || battle::DetachedMagicCircleOrigin(World, Unit))
        {
            if (Name.IsEmpty())
                Name = RegimentMagicLabels::MagicSchoolName(Officer->magic_school);
            return {Unit.regiment, MoveTemp(Name), RegimentMagicLabels::BrokenMagicCircleName()};
        }
    }
    const auto* Regiment = battle::FindRegiment(World, Unit.regiment);
    return {Unit.regiment, MoveTemp(Name),
        FigureRole(World, Unit, Regiment, Officer == World.officers.end() ? nullptr : &*Officer)};
}

void FRegimentBattleReportAccumulator::PreparePossession(const battle::World& World,
    std::span<const battle::CommandEnvelope> Commands)
{
    if (!PreparedIdentities.IsEmpty())
        PreparedIdentities.Reset();
    PreparedFromTick = World.tick;
    const auto SaveCandidate = [&](battle::UnitId Id)
    {
        if (!Id || CardsByUnit.Contains(Id.value) || PreparedIdentities.Contains(Id.value))
            return;
        if (const auto* Unit = battle::FindUnit(World, Id); Unit && Unit->alive)
            PreparedIdentities.Add(Id.value, DescribeCharacter(World, *Unit));
    };
    SaveCandidate(World.controlled);
    const auto SaveCommands = [&](std::span<const battle::CommandEnvelope> Packets)
    {
        for (const auto& Packet : Packets)
            if (Packet.tick <= World.tick && Packet.command.kind == battle::CommandKind::AcquireControl)
                SaveCandidate(Packet.command.unit);
    };
    SaveCommands(Commands);
    SaveCommands(World.commands);
}

int32 FRegimentBattleReportAccumulator::RegisterCharacter(const battle::World& World, battle::UnitId Id)
{
    if (const int32* Index = CardsByUnit.Find(Id.value))
        return *Index;
    if (!Id)
        return INDEX_NONE;
    const auto* Unit = battle::FindUnit(World, Id);
    const auto* Prepared = World.tick > 0 && PreparedFromTick == World.tick - 1
        ? PreparedIdentities.Find(Id.value) : nullptr;
    if (!Prepared && !Unit)
        return INDEX_NONE;
    const FCharacterIdentity Identity = Prepared ? *Prepared : DescribeCharacter(World, *Unit);
    const int32 Index = Report.PersonalCards.AddDefaulted();
    CardsByUnit.Add(Id.value, Index);
    auto& Card = Report.PersonalCards[Index];
    Card.Unit = Id;
    Card.FirstRegiment = Identity.Regiment;
    Card.Role = Identity.Role;
    Card.Name = Identity.Name;
    return Index;
}

void FRegimentBattleReportAccumulator::ObservePersonalEvent(const battle::World& World, const battle::BattleEvent& Event,
    int32& PlayedCard)
{
    using EEvent = battle::EventKind;
    if (Event.kind == EEvent::ControlChanged)
    {
        if (Event.reason == "player acquired control")
        {
            PlayedCard = RegisterCharacter(World, Event.target);
            CrossingSample.Reset();
        }
        else if (Event.reason == "returning to formation" || Event.reason == "returned to group command")
        {
            PlayedCard = INDEX_NONE;
            CrossingSample.Reset();
        }
        // Core publishes death-related control loss before the casualty in the same step.
        return;
    }
    if (Event.kind == EEvent::HeroicDeed)
    {
        // A projectile or a rally may finish after control has passed to another figure.
        // Capture already has an authoritative, named episode from StandardCaptured.
        using D = battle::HeroicDeed;
        if (Event.deed == D::StandardCaptured || Event.deed == D::None)
            return;
        const int32 Index = RegisterCharacter(World, Event.source);
        if (Index == INDEX_NONE)
            return;
        auto& Hero = Report.PersonalCards[Index];
        if (Event.deed == D::Rallied)
        {
            ++Hero.Rallies;
            Remember(Hero, EMoment::Rally, Event.tick, Event.regiment);
        }
        else
            Remember(Hero, EMoment::Heroism, Event.tick, Event.regiment, &Event);
        return;
    }
    if (Event.kind == EEvent::SpellResolved)
    {
        int32 CasterCard = INDEX_NONE;
        if (const auto* Spell = PersonalSpells.Find(Event.source.value); Spell && Spell->Due == Event.due_tick)
        {
            CasterCard = Spell->Card;
            PersonalSpells.Remove(Event.source.value);
        }
        else if (PlayedCard != INDEX_NONE && Report.PersonalCards[PlayedCard].Unit == Event.source &&
            Event.due_tick == World.tick)
        {
            // Time Rift is the only instant cast and is excluded from automatic magic.
            const auto Cast = std::ranges::lower_bound(World.magic_casts, Event.source, {}, &battle::MagicCastState::caster);
            if (Cast != World.magic_casts.end() && Cast->caster == Event.source && Cast->spell == battle::SpellKind::BookTimeRift)
                CasterCard = PlayedCard;
        }
        if (Event.hit && CasterCard != INDEX_NONE)
        {
            auto& Caster = Report.PersonalCards[CasterCard];
            ++Caster.SuccessfulSpells;
            Remember(Caster, EMoment::Spell, Event.tick);
        }
        return;
    }
    if (PlayedCard == INDEX_NONE)
        return;
    auto& Card = Report.PersonalCards[PlayedCard];
    if (Event.kind == EEvent::OrderChanged && Event.reason.starts_with("rallied: ") &&
        battle::CanCommandRegiment(World, Card.Unit, Event.regiment) &&
        !std::ranges::any_of(World.events, [&](const auto& Other)
        {
            return Other.kind == EEvent::HeroicDeed && Other.deed == battle::HeroicDeed::Rallied &&
                Other.regiment == Event.regiment;
        }))
    {
        ++Card.Rallies;
        Remember(Card, EMoment::Rally, Event.tick, Event.regiment);
    }
    if (Event.source != Card.Unit)
        return;
    switch (Event.kind)
    {
    case EEvent::AttackLaunched:
        PersonalAttacks.Add({Event.id, Event.due_tick, PlayedCard});
        break;
    case EEvent::Parried:
    {
        const auto* Attacker = battle::FindUnit(World, Event.target);
        const auto* Defender = battle::FindUnit(World, Card.Unit);
        if (Attacker && Defender && battle::UnitTeam(World, *Attacker) != battle::UnitTeam(World, *Defender))
        {
            ++Card.Parries;
            Remember(Card, EMoment::Parry, Event.tick);
        }
        break;
    }
    case EEvent::StandardRecovered:
        ++Card.StandardsRecovered;
        Remember(Card, EMoment::StandardRecovered, Event.tick, Event.regiment);
        break;
    case EEvent::StandardCaptured:
        ++Card.StandardsCaptured;
        Remember(Card, EMoment::StandardCaptured, Event.tick, Event.regiment);
        break;
    case EEvent::OfficerOrder:
        ++Card.VoiceOrders;
        Remember(Card, EMoment::Order, Event.tick, Event.regiment);
        break;
    default: break;
    }
}

void FRegimentBattleReportAccumulator::ObservePersonalDeath(const battle::World& World, const battle::BattleEvent& Event,
    const battle::UnitState& Target)
{
    if (const int32* Fallen = CardsByUnit.Find(Target.id.value))
        Remember(Report.PersonalCards[*Fallen], EMoment::Death, Event.tick);
    const auto* Launch = Event.cause ? PersonalAttacks.FindByPredicate([Cause = Event.cause](const auto& Attack)
    {
        return Attack.Id == Cause;
    }) : nullptr;
    if (!Launch || Event.source != Report.PersonalCards[Launch->Card].Unit)
        return;
    if (const auto* Source = battle::FindUnit(World, Event.source); Source &&
        battle::UnitTeam(World, *Source) != battle::UnitTeam(World, Target))
    {
        auto& Card = Report.PersonalCards[Launch->Card];
        ++Card.EnemyDefeats;
        if (!std::ranges::any_of(World.events, [&](const auto& Other)
            {
                return Other.kind == battle::EventKind::HeroicDeed && Other.source == Event.source &&
                    Other.cause == Event.cause && (Other.deed == battle::HeroicDeed::OfficerDefeated ||
                    Other.deed == battle::HeroicDeed::DuelWon);
            }))
            Remember(Card, EMoment::EnemyDefeated, Event.tick);
    }
}

void FRegimentBattleReportAccumulator::ObservePersonalTick(const battle::World& World,
    const battle::PersonalContribution& Contribution, bool bCrestHeld)
{
    const int32 Index = RegisterCharacter(World, Contribution.controlled);
    if (Index == INDEX_NONE)
    {
        CrossingSample.Reset();
        return;
    }
    auto& Card = Report.PersonalCards[Index];
    ++Card.PlayedTicks;
    for (const battle::RegimentId Saved : Contribution.saved_regiments)
    {
        ++Card.PanicSaves;
        Remember(Card, EMoment::PanicAverted, World.tick, Saved);
    }
    // At the end of the command's starting step, a manual windup has exactly this much time left.
    const auto Cast = std::ranges::lower_bound(World.magic_casts, Card.Unit, {}, &battle::MagicCastState::caster);
    if (Cast != World.magic_casts.end() && Cast->caster == Card.Unit && !Cast->automatic &&
        Cast->due_tick > World.tick && Cast->due_tick - World.tick == battle::MagicWindupTicks - 1)
        PersonalSpells.Add(Card.Unit.value, {Cast->due_tick, Index});

    if (PersonalZone.Kind == EObjective::None)
        return;
    const auto* Actor = battle::FindUnit(World, Card.Unit);
    if (!Actor || !Actor->alive || !IsOnFooting(World, *Actor))
    {
        CrossingSample.Reset();
        return;
    }
    if (PersonalZone.Kind == EObjective::Crest)
    {
        if (bCrestHeld && World.scenario.hill && battle::UnitTeam(World, *Actor) == 0 &&
            battle::OnHillCrest(*World.scenario.hill, Actor->pose.position))
        {
            ++Card.ObjectiveTicks;
            Remember(Card, EMoment::ObjectiveHeld, World.tick);
        }
        return;
    }

    if (!InCrossing(Actor->pose.position, PersonalZone))
    {
        CrossingSample.Reset();
        return;
    }
    if (CrossingSample && World.tick - *CrossingSample < FRegimentBattlePlayback::StepsPerSecond)
        return;
    const int32 Team = battle::UnitTeam(World, *Actor);
    const bool bClear = std::ranges::none_of(World.units, [&](const auto& Unit)
    {
        return Unit.alive && InCrossing(Unit.pose.position, PersonalZone) &&
            battle::UnitTeam(World, Unit) != Team && IsOnFooting(World, Unit);
    });
    if (bClear && CrossingSample && bCrossingWasClear)
    {
        Card.ObjectiveTicks += World.tick - *CrossingSample;
        Remember(Card, EMoment::ObjectiveHeld, *CrossingSample);
    }
    CrossingSample = World.tick;
    bCrossingWasClear = bClear;
}

void FRegimentBattleReportAccumulator::FinishPersonalCards(const battle::World& World)
{
    for (auto& Card : Report.PersonalCards)
    {
        if (const auto* Unit = battle::FindUnit(World, Card.Unit))
            Card.bAliveAtEnd = Unit->alive;
        if (const int32* Row = RowsByRegiment.Find(Card.FirstRegiment.value))
        {
            Card.Regiment = Report.Rows[*Row].Name;
            Card.CohortSize = Report.Rows[*Row].Count.Starting;
            Card.CohortSurvivors = Report.Rows[*Row].Count.Living;
        }
        Card.Episodes.StableSort([](const auto& A, const auto& B)
        {
            return A.Tick != B.Tick ? A.Tick < B.Tick : A.Kind < B.Kind;
        });
        for (auto& Episode : Card.Episodes)
        {
            if (Episode.Kind == EMoment::Heroism)
                continue;
            const int32* Row = RowsByRegiment.Find(Episode.Regiment.value);
            Episode.Description = EpisodeText(Episode.Kind, Row ? Report.Rows[*Row].Name : FText::GetEmpty(),
                PersonalZone.Kind);
        }
    }
}

#undef LOCTEXT_NAMESPACE
