#include "RegimentBattleCrisisPresentation.h"

#define LOCTEXT_NAMESPACE "RegimentBattleCrisis"

namespace RegimentBattleCrisisPresentation
{
FRegimentBattleCrisisCard Describe(const RegimentBattleCrisis::Result& Situation)
{
    using namespace RegimentBattleCrisis;
    FRegimentBattleCrisisCard Card;
    Card.State = Situation.state;
    switch (Situation.kind)
    {
    case Kind::Breach:
        if (Situation.siege_contact == SiegeContact::BreachedWall)
        {
            Card.Title = LOCTEXT("Breach", "Пролом в стене");
            Card.Detail = LOCTEXT("BreachRisk", "Враг может войти в крепость.");
            Card.Guidance = LOCTEXT("BreachHelp", "Прикройте проход со двора.");
        }
        else if (Situation.siege_contact == SiegeContact::OpenGate)
        {
            Card.Title = LOCTEXT("OpenGate", "Бой у открытых ворот");
            Card.Detail = LOCTEXT("GateRisk", "Враг может пройти во двор.");
            Card.Guidance = LOCTEXT("GateHelp", "Удерживайте проход у ворот.");
        }
        else
        {
            Card.Title = LOCTEXT("WallWalk", "Бой на стене");
            Card.Detail = LOCTEXT("WallWalkRisk", "Враг вышел на стену.");
            Card.Guidance = LOCTEXT("WallWalkHelp", "Поддержите защитников стены.");
        }
        break;
    case Kind::Crossing:
        Card.Title = LOCTEXT("Crossing", "Бой за переправу");
        Card.Detail = LOCTEXT("CrossingRisk", "Враг может захватить проход.");
        Card.Guidance = LOCTEXT("CrossingHelp", "Удерживайте выход с переправы.");
        break;
    case Kind::Artillery:
        Card.Title = LOCTEXT("Artillery", "Конница у батареи");
        Card.Detail = LOCTEXT("ArtilleryRisk", "Расчёты под угрозой атаки.");
        Card.Guidance = LOCTEXT("ArtilleryHelp", "Прикройте батарею пехотой.");
        break;
    case Kind::Flank:
        Card.Title = Situation.flank == FlankSide::Left ? LOCTEXT("FlankLeft", "Удар слева")
            : Situation.flank == FlankSide::Right ? LOCTEXT("FlankRight", "Удар справа")
            : LOCTEXT("Flank", "Удар во фланг");
        Card.Detail = LOCTEXT("FlankRisk", "Враг выходит к краю строя.");
        Card.Guidance = LOCTEXT("FlankHelp", "Разверните строй к угрозе.");
        break;
    case Kind::Distress:
        Card.Title = LOCTEXT("Distress", "Полк под давлением");
        Card.Detail = LOCTEXT("DistressRisk", "Строй может рассыпаться.");
        Card.Guidance = LOCTEXT("DistressHelp", "Поддержите полк соседним отрядом.");
        break;
    }

    switch (Situation.state)
    {
    case State::Active:
        if (!Situation.actionable)
            Card.Guidance = LOCTEXT("ChangeUnconfirmed", "Обстановка меняется.");
        return Card;
    case State::Relieved:
        Card.Detail = LOCTEXT("Relieved", "Непосредственная угроза миновала.");
        break;
    case State::Lost:
        switch (Situation.kind)
        {
        case Kind::Breach:
        case Kind::Crossing:
            Card.Detail = LOCTEXT("PositionLost", "Противник занял участок.");
            break;
        case Kind::Artillery:
            Card.Detail = LOCTEXT("BatteryLost", "Батарея потеряна.");
            break;
        case Kind::Flank:
        case Kind::Distress:
            Card.Detail = LOCTEXT("RegimentLost", "Полк выбыл из боя.");
            break;
        }
        break;
    case State::Ended:
        Card.Detail = LOCTEXT("Ended", "Ситуация изменилась.");
        break;
    }
    Card.Guidance = FText::GetEmpty();
    return Card;
}

FText Destination(FVector Position, FVector ViewPoint, double ViewYaw)
{
    const FVector Offset = Position - ViewPoint;
    const int32 Meters = FMath::RoundToInt(Offset.Size2D() / 100.0);
    if (Meters <= 2)
        return LOCTEXT("Close", "Участок рядом");
    const double Bearing = FMath::UnwindDegrees(Offset.Rotation().Yaw - ViewYaw);
    const int32 Sector = (FMath::RoundToInt(Bearing / 45.0) + 8) % 8;
    const FText Directions[] = {
        LOCTEXT("Ahead", "Прямо"), LOCTEXT("AheadRight", "Впереди справа"), LOCTEXT("Right", "Справа"),
        LOCTEXT("BehindRight", "Сзади справа"), LOCTEXT("Behind", "Сзади"), LOCTEXT("BehindLeft", "Сзади слева"),
        LOCTEXT("Left", "Слева"), LOCTEXT("AheadLeft", "Впереди слева")
    };
    return FText::Format(LOCTEXT("DirectionAndDistance", "{0} · {1} м"), Directions[Sector], FText::AsNumber(Meters));
}
}

#undef LOCTEXT_NAMESPACE
