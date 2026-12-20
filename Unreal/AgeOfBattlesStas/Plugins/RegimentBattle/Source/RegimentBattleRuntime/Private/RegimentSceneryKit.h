#pragma once

#include "RegimentFieldScenery.h"

namespace RegimentSceneryKit
{
// Match the moving shore in RegimentRiverMaterial.py. The simulation owns the
// wider exclusion strip, so only sample this curve outside its ford openings.
inline double StreamBank(double Y, double Side, bool bSurvey)
{
    constexpr double Width = 100. * battle::MarchRiverHalfWidth;
    if (!bSurvey)
        return Side * Width;
    const double Variation = .64 * FMath::Sin(Y * .0011 + .9) + .23 * FMath::Sin(Y * .0027 + 1.2);
    const double Half = Width * (.47 + .14 * Variation);
    const double Turns = .65 * FMath::Sin(Y * .00105 + .3) + .27 * FMath::Sin(Y * .00029 + 1.1) +
        .08 * FMath::Sin(Y * .0035);
    const double Breaks = .6 * FMath::Sin(Y * .0093 + .8 * FMath::Sin(Y * .0023));
    return (Width * .92 - Half) * Turns + Side * (Half + Width * .045 * Breaks);
}

inline void PlantPair(FRegimentFieldScenery& Layout, FVector2D P, FRegimentFieldScenery::FHeight Height,
    double Yaw, double Scale)
{
    // Both trunks and the two small shrubs are part of the same imported mesh.
    double Base = Height(P);
    for (const FVector2D Root : {FVector2D(-250., -65.), FVector2D(190., 45.),
                               FVector2D(-350., 10.), FVector2D(90., 120.)})
        Base = FMath::Min(Base, Height(P + Root.GetRotated(Yaw) * Scale));
    Layout.PlaceDecoration(TEXT("WoodEdgeSparse"), FVector(P, Base - 12. * Scale), Yaw, FVector(Scale));
}
}
