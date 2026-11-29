#pragma once

#include "Math/Vector2D.h"

class FRegimentHintMotion
{
public:
    void Reset() { Regiment = 0; }

    bool IsStationary(uint64 InRegiment, FVector2D Position, double BattleSeconds)
    {
        if (Regiment != InRegiment || BattleSeconds < LastMotion ||
            FVector2D::DistSquared(Position, Anchor) >= 1.0)
        {
            Regiment = InRegiment;
            Anchor = Position;
            LastMotion = BattleSeconds;
        }
        return BattleSeconds - LastMotion >= 10.0;
    }

private:
    uint64 Regiment = 0;
    FVector2D Anchor = FVector2D::ZeroVector;
    double LastMotion = 0.0;
};
