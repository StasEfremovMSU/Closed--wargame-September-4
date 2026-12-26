#include "RegimentSiegePotential.h"
#include "Misc/Parse.h"

THIRD_PARTY_INCLUDES_START
#include "battle/FieldPotential.h"
THIRD_PARTY_INCLUDES_END

#define LOCTEXT_NAMESPACE "RegimentFieldPotential"

namespace RegimentSiegePotential
{
namespace
{
FText SectorName(battle::FieldSector Sector)
{
    using enum battle::FieldSector;
    switch (Sector)
    {
    case Hold: return LOCTEXT("Hold", "Удержание позиции");
    case Support: return LOCTEXT("Support", "Поддержка");
    case Front: return LOCTEXT("Front", "Фронт");
    case LeftFlank: return LOCTEXT("Left", "Левый фланг");
    case RightFlank: return LOCTEXT("Right", "Правый фланг");
    case RearLeft: return LOCTEXT("RearLeft", "Тыл слева");
    case RearRight: return LOCTEXT("RearRight", "Тыл справа");
    }
    return FText::GetEmpty();
}

FText RejectionReason(battle::FieldRejection Rejection)
{
    using enum battle::FieldRejection;
    switch (Rejection)
    {
    case None: return FText::GetEmpty();
    case NoObservation: return LOCTEXT("NoObservation", "Цель вне наблюдения");
    case PlayerAxis: return LOCTEXT("PlayerAxis", "Ось задана игроком");
    case HoldsLine: return LOCTEXT("HoldsLine", "Полк держит линию");
    case Ineligible: return LOCTEXT("Ineligible", "Манёвр недоступен");
    case OutwardRanks: return LOCTEXT("OutwardRanks", "Круговая оборона");
    case RearScreened: return LOCTEXT("RearScreened", "Тыл прикрыт");
    case ReservedWidth: return LOCTEXT("ReservedWidth", "Подход занят");
    case BeyondLimit: return LOCTEXT("BeyondLimit", "Слишком далеко");
    case Terrain: return LOCTEXT("Terrain", "Преграда");
    case NoRoute: return LOCTEXT("NoRoute", "Нет пути");
    case Commitment: return LOCTEXT("Commitment", "Манёвр уже назначен");
    case Outscored: return LOCTEXT("Outscored", "Меньше выгоды");
    }
    return FText::GetEmpty();
}

bool IsApproach(const battle::FieldCandidate& Candidate)
{
    return Candidate.sector == battle::FieldSector::Front || battle::IsFieldManeuver(Candidate.sector);
}
}

bool UseTacticalCommand(const TCHAR* CommandLine)
{
    return FParse::Param(CommandLine, TEXT("RegimentTacticalCommand")) &&
        !FParse::Param(CommandLine, TEXT("RegimentLegacyCommand"));
}

void BuildFieldView(FView& View, const battle::FieldPotential& Potential, const battle::Vec3& MoverAt,
    bool bFieldEnabled, TFunctionRef<FVector(const battle::Vec3&)> WorldLocation)
{
    View.FieldMarkers.Reset();
    View.Patches.Reset();
    View.Routes.Reset();
    if (!bFieldEnabled)
    {
        View.FieldStatus = LOCTEXT("InactiveRules", "В этом бою оценка полевых манёвров отключена.");
        return;
    }
    if (!Potential.mover)
    {
        View.FieldStatus = LOCTEXT("SelectRegiment", "Выберите полк или возьмите командование полком.");
        return;
    }

    using battle::command::Allegiance;
    const auto IsEnemy = [](const battle::command::KnownContact& Contact) { return Contact.allegiance == Allegiance::Enemy; };
    const auto Contact = std::ranges::find_if(Potential.observations, [&](const auto& Entry)
    {
        return IsEnemy(Entry) && Entry.regiment == Potential.target;
    });
    if (Contact == Potential.observations.end() || Potential.candidates.empty())
    {
        View.FieldStatus = std::ranges::any_of(Potential.observations, IsEnemy)
            ? LOCTEXT("NoAssignment", "У полка сейчас нет манёвра к наблюдаемой цели.")
            : LOCTEXT("NoEnemy", "У командования полка нет наблюдаемой цели.");
        return;
    }

    const battle::FieldCandidate* Winner = Potential.selected && *Potential.selected < Potential.candidates.size()
        ? &Potential.candidates[*Potential.selected] : nullptr;
    View.FieldStatus = Winner
        ? FText::Format(LOCTEXT("Preferred", "Предпочтительно · {0}"), SectorName(Winner->sector))
        : LOCTEXT("NoWinner", "Доступный подход не выбран.");

    float Lowest = TNumericLimits<float>::Max();
    float Highest = TNumericLimits<float>::Lowest();
    for (const auto& Candidate : Potential.candidates)
        if (Candidate.target == Potential.target && IsApproach(Candidate) && Candidate.rejection == battle::FieldRejection::None)
        {
            Lowest = FMath::Min(Lowest, Candidate.score);
            Highest = FMath::Max(Highest, Candidate.score);
        }

    const auto Ground = [&](battle::Vec3 At)
    {
        At.z = 0.f;
        return WorldLocation(At) + FVector(0., 0., FieldLiftCm);
    };
    for (const auto& Candidate : Potential.candidates)
    {
        if (Candidate.target != Potential.target || !IsApproach(Candidate))
            continue;

        const bool bPreferred = &Candidate == Winner;
        const bool bRejected = Candidate.rejection != battle::FieldRejection::None;
        const float Heat = Highest > Lowest ? FMath::Clamp((Candidate.score - Lowest) / (Highest - Lowest), 0.f, 1.f) : .65f;
        const auto Color = bRejected ? FieldRejectedColor() : FieldHeatColor(Heat);
        const auto Position = Candidate.pose.position;
        const auto Delta = Position - Contact->estimated_pose.position;
        const float Width = FMath::Clamp(.32f * FMath::Sqrt(Delta.x * Delta.x + Delta.y * Delta.y), 1.5f, 4.f);
        const auto Forward = battle::Forward(Candidate.pose.yaw);
        const auto Across = battle::Right(Candidate.pose.yaw);
        FPatch Patch;
        Patch.Center = Ground(Position);
        Patch.Color = Color.CopyWithNewOpacity(bRejected ? .42f : bPreferred ? .79f : .63f);
        for (int32 Index = 0; Index < PatchSides; ++Index)
        {
            const float Angle = (2.f * PI / PatchSides) * Index;
            Patch.Rim[Index] = Ground(Position + Forward * (.62f * Width * FMath::Cos(Angle)) +
                Across * (Width * FMath::Sin(Angle)));
        }
        View.Patches.Add(Patch);
        View.FieldMarkers.Add({Patch.Center, SectorName(Candidate.sector), RejectionReason(Candidate.rejection),
            Color, bPreferred, bRejected});
    }

    if (Winner && Winner->rejection == battle::FieldRejection::None && !Winner->route.empty())
    {
        auto& Path = View.Routes.AddDefaulted_GetRef();
        Path.Add(Ground(MoverAt));
        constexpr double GroundSampleMeters = 1.5;
        auto Previous = MoverAt;
        for (const auto& Waypoint : Winner->route)
        {
            const auto Delta = Waypoint.position - Previous;
            const int32 Samples = FMath::Max(1, FMath::CeilToInt(FMath::Sqrt(Delta.x * Delta.x + Delta.y * Delta.y) /
                GroundSampleMeters));
            for (int32 Sample = 1; Sample <= Samples; ++Sample)
                Path.Add(Ground(Previous + Delta * (float(Sample) / Samples)));
            Previous = Waypoint.position;
        }
    }
}
}

#undef LOCTEXT_NAMESPACE
