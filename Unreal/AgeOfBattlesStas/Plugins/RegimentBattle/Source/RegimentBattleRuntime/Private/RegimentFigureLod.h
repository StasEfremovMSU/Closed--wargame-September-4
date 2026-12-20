#pragma once

#include "Containers/Array.h"
#include "Containers/Set.h"

int32 RegimentDetailPreset();
inline double RegimentDetailScale(int32 Preset)
{
    constexpr double Scales[] = {.6, 1., 1.5, 2.};
    return Preset >= 0 && Preset < 4 ? Scales[Preset] : 1.;
}

inline constexpr int32 RichFigureLimit = 160;

enum class ERegimentLodPriority : uint8
{
    Troop, Rank, Command, Escort, Controlled
};

inline double RegimentRichFigureDistance(int32 FigureCount, ERegimentLodPriority Priority = ERegimentLodPriority::Troop)
{
    const double Distance = FigureCount <= RichFigureLimit ? 19200.0 : 7350.0;
    if (Priority >= ERegimentLodPriority::Command)
        return Distance * 2.0;
    return Priority == ERegimentLodPriority::Rank ? Distance * 1.25 : Distance;
}

struct FRegimentLodCandidate
{
    uint64 Id;
    double DistanceSquared;
    bool bAlreadyRich;
    ERegimentLodPriority Priority = ERegimentLodPriority::Troop;
};

inline void SelectRegimentRichFigures(TArray<FRegimentLodCandidate>& Candidates, int32 Limit, int32 Promotions,
    TSet<uint64>& Selected)
{
    Selected.Reset();
    Candidates.Sort([](const FRegimentLodCandidate& Left, const FRegimentLodCandidate& Right)
    {
        if (Left.Priority != Right.Priority)
            return Left.Priority > Right.Priority;
        const double LeftRank = Left.DistanceSquared * (Left.bAlreadyRich ? .82 : 1.0);
        const double RightRank = Right.DistanceSquared * (Right.bAlreadyRich ? .82 : 1.0);
        return LeftRank == RightRank ? Left.Id < Right.Id : LeftRank < RightRank;
    });

    for (const auto& Candidate : Candidates)
    {
        if (Selected.Num() == Limit)
            break;
        if (!Candidate.bAlreadyRich)
        {
            if (Promotions == 0)
                continue;
            --Promotions;
        }
        Selected.Add(Candidate.Id);
    }
}
