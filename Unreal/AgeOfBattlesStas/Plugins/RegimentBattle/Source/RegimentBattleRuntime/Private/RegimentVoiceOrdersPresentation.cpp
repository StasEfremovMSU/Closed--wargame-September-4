#include "RegimentVoiceOrdersPresentation.h"

#include "RegimentLocalVoice.h"
#include "RegimentVoiceOrderSupport.h"
#include "battle/FortressEquipment.h"
#include "battle/Magic.h"

#define LOCTEXT_NAMESPACE "RegimentVoiceOrders"

namespace RegimentVoiceOrders
{
FText Phrase(battle::OfficerOrderAction Action)
{
    return battle::IsOfficerOrderAction(Action) ? FText::FromString(Phrases[size_t(Action) - 1]) : FText::GetEmpty();
}

FText Effect(battle::OfficerOrderAction Action)
{
    using A = battle::OfficerOrderAction;
    switch (Action)
    {
    case A::FollowMe: return LOCTEXT("FollowMeEffect", "Полк на 5 с следует за вами на 25% быстрее.");
    case A::HoldFormation: return LOCTEXT("HoldEffect", "5 с полк лучше держит строй под натиском и устойчивее к панике.");
    case A::Advance: return LOCTEXT("AdvanceEffect", "Короткий бросок по направлению строя. Удары в строю сильнее расшатывают врага.");
    case A::CloseRanks: return LOCTEXT("CloseRanksEffect", "4 с бойцы быстрее закрывают разрывы и занимают свободные места в строю.");
    case A::RallyToStandard: return LOCTEXT("StandardEffect", "8 с полк собирается у живого знаменосца. Бегущие быстрее оправляются в безопасности.");
    case A::Volley: return LOCTEXT("VolleyEffect", "Через 0,6 с готовые стрелки дают один залп по доступным целям.");
    case A::StandFast: return LOCTEXT("StandFastEffect", "5 с полк сильнее сопротивляется бегству, но быстрее устаёт.");
    default: return FText::GetEmpty();
    }
}

FText Reason(battle::OfficerOrderStatus Status)
{
    using S = battle::OfficerOrderStatus;
    switch (Status)
    {
    case S::Ready: return LOCTEXT("Ready", "Готово");
    case S::Disabled: return LOCTEXT("Disabled", "Недоступно в этом бою");
    case S::NoOfficer: return LOCTEXT("NoOfficer", "Нужен строевой офицер");
    case S::NoRegiment: return LOCTEXT("NoRegiment", "Выберите полк");
    case S::EnemyRegiment: return LOCTEXT("EnemyRegiment", "Вражеский полк");
    case S::OutsideCommand: return LOCTEXT("OutsideCommand", "Вне подчинения");
    case S::OutOfRange: return LOCTEXT("OutOfRange", "Вне слышимости");
    case S::UnsuitableTroops: return LOCTEXT("UnsuitableTroops", "Полк не подходит");
    case S::Routed: return LOCTEXT("Routed", "Полк бежит");
    case S::Busy: return LOCTEXT("Busy", "Полк занят");
    case S::Cooldown: return LOCTEXT("Cooldown", "Восстановление");
    case S::NoStandard: return LOCTEXT("NoStandard", "Нет знаменосца рядом");
    case S::FireCeased: return LOCTEXT("FireCeased", "Огонь прекращён");
    case S::NoShooters: return LOCTEXT("NoShooters", "Нет готовых стрелков");
    case S::NoTarget: return LOCTEXT("NoTarget", "Нет доступной цели");
    case S::NoPath: return LOCTEXT("NoPath", "Нет прохода для строя");
    }
    return FText::GetEmpty();
}

FText Rejection(std::string_view EventReason)
{
    using S = battle::OfficerOrderStatus;
    for (uint8 Index = uint8(S::Disabled); Index <= uint8(S::NoPath); ++Index)
        if (battle::OfficerOrderRejectionReason(S(Index)) == EventReason)
            return Reason(S(Index));
    return LOCTEXT("GenericRejection", "Приказ отклонён");
}

FText Seconds(battle::Tick Now, battle::Tick Deadline)
{
    FNumberFormattingOptions Format;
    Format.SetUseGrouping(false).SetMinimumFractionalDigits(1).SetMaximumFractionalDigits(1);
    return FText::Format(LOCTEXT("Seconds", "{0}\u00A0с"), FText::AsNumber(double(RemainingTenths(Now, Deadline)) / 10., &Format));
}

const battle::UnitState* RelaySpeaker(const battle::World& World, const battle::BattleEvent& Accepted,
    battle::RegimentId OriginalJuniorRegiment)
{
    if (!IsVoiceAcceptance(Accepted) || !Accepted.target || Accepted.source == Accepted.target ||
        World.outcome != battle::BattleOutcome::Running || World.controlled != Accepted.source)
        return nullptr;
    const auto* Issuer = battle::FindUnit(World, Accepted.source);
    const auto* Junior = battle::FindUnit(World, Accepted.target);
    const auto* Recipient = battle::FindRegiment(World, Accepted.regiment);
    if (!Issuer || !Issuer->alive || !Junior || !Junior->alive || !Recipient ||
        Junior->regiment != OriginalJuniorRegiment || battle::UnitTeam(World, *Junior) != Recipient->team ||
        Junior->skirmisher || Junior->skirmisher_returning ||
        battle::IsTimeSuspended(World, Junior->regiment, Junior->id) || battle::IsSiegeEquipmentCrew(World, Junior->id))
        return nullptr;
    const auto Signal = battle::AssessLocalSignal(World, Accepted.source, Accepted.regiment);
    return Signal.status == battle::LocalSignalStatus::Ready &&
        battle::Distance(Issuer->pose.position, Junior->pose.position) <= Signal.range_m ? Junior : nullptr;
}
}

#undef LOCTEXT_NAMESPACE
