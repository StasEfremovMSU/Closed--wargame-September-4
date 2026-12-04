#include "RegimentPalaepaphosSettlement.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "RegimentPalaepaphosGround.h"
#include <algorithm>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPalaepaphosSettlementTest, "RegimentBattle.Presentation.PalaepaphosSettlement",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FPalaepaphosSettlementTest::RunTest(const FString&)
{
    const battle::MarchField Field{200, 122};
    const FVector2D Half(10000., 6100.);
    const auto SlopingGround = [](const FVector2D& P) { return .13 * P.X - .09 * P.Y; };
    const auto Footprints = battle::MarchPalaepaphosHouses(Field);
    const auto Rear = BuildPalaepaphosRearHouses(Field, SlopingGround);
    const auto Exterior = BuildPalaepaphosExteriorSettlement(Half, SlopingGround);
    if (!TestTrue(TEXT("The rear town has house shells and a district beyond the field"),
                  Rear.Num() > 80 && Exterior.Num() > Rear.Num()))
        return false;

    for (const auto& Box : Rear)
    {
        const auto Along = FVector2D(.5 * Box.Size.X, 0.).GetRotated(Box.Yaw);
        const auto Across = FVector2D(0., .5 * Box.Size.Y).GetRotated(Box.Yaw);
        const FVector Extent(FMath::Abs(Along.X) + FMath::Abs(Across.X),
            FMath::Abs(Along.Y) + FMath::Abs(Across.Y), .5 * Box.Size.Z);
        const auto Low = Box.Position - Extent;
        const auto High = Box.Position + Extent;
        TestTrue(TEXT("Rear architecture fits its simulated movement obstacle"),
            std::ranges::any_of(Footprints, [&](const auto& Footprint)
            {
                return Low.X >= 100. * Footprint.min_x - .01 && High.X <= 100. * Footprint.max_x + .01 &&
                       Low.Y >= 100. * Footprint.min_y - .01 && High.Y <= 100. * Footprint.max_y + .01;
            }));
    }
    for (const auto& Box : Exterior)
    {
        const double Radius = .5 * FVector2D(Box.Size.X, Box.Size.Y).Size();
        TestTrue(TEXT("Exterior dwellings and yard props stay outside playable terrain"),
            Box.Position.X - Radius >= Half.X || Box.Position.Y - Radius >= Half.Y);
    }
    const auto Fort = battle::MarchFortressLayout(Field, battle::MarchTerrain::Palaepaphos);
    const auto Lanes = BuildPalaepaphosCivicLanes(Field, Fort);
    int32 Columns = 0;
    for (const auto& Box : Exterior)
    {
        if (!Box.bRound || Box.Size.Z < 150.)
            continue;
        ++Columns;
        for (const auto& Lane : Lanes)
        {
            const FVector2D Start = Lane.Start * 100.;
            const FVector2D Delta = (Lane.End - Lane.Start) * 100.;
            const auto Point = FVector2D(Box.Position);
            const double Along = FMath::Clamp(FVector2D::DotProduct(Point - Start, Delta) / Delta.SizeSquared(), 0., 1.);
            TestTrue(TEXT("The temple colonnade leaves the civic lanes open"),
                FVector2D::Distance(Point, Start + Delta * Along) > Lane.HalfWidth * 100. + .5 * Box.Size.X);
        }
    }
    TestEqual(TEXT("The exterior quarter has a four-column temple porch"), Columns, 4);
    const auto Foundation = Rear.FindByPredicate([](const FPalaepaphosBox& Box)
    {
        return Box.Size.X >= 650. && Box.Size.Y >= 550. && Box.Finish == EPalaepaphosFinish::StoneShade;
    });
    if (!TestNotNull(TEXT("There is a full masonry footing under the near house"), Foundation))
        return false;
    for (const double X : {-1., 1.})
        for (const double Y : {-1., 1.})
        {
            const FVector Lower = Foundation->Position + .5 * Foundation->Size * FVector(X, Y, -1.);
            TestTrue(TEXT("Each footing corner is embedded in the terrain"),
                Lower.Z < SlopingGround(FVector2D(Lower.X, Lower.Y)));
        }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPalaepaphosGatePiersTest, "RegimentBattle.Presentation.PalaepaphosGatePiers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FPalaepaphosGatePiersTest::RunTest(const FString&)
{
    const auto Fort = battle::MarchFortressLayout({200, 122}, battle::MarchTerrain::Palaepaphos);
    const auto Piers = battle::MarchFortressGatePiers(Fort);
    const auto Masonry = BuildPalaepaphosGatePiers(Fort);
    if (!TestTrue(TEXT("Stonework articulates the two exterior cheeks"), Masonry.Num() >= 4))
        return false;
    for (const auto& Box : Masonry)
    {
        const auto Low = Box.Position - .5 * Box.Size;
        const auto High = Box.Position + .5 * Box.Size;
        TestTrue(TEXT("Permanent accents stay inside the piers and beneath the occupied roof"),
            High.Z < 100. * battle::MarchFortressGateWalkHeight(Fort) &&
            std::ranges::any_of(Piers, [&](const auto& Pier)
            {
                return Low.X >= 100. * Pier.min_x - .01 && High.X <= 100. * Pier.max_x + .01 &&
                       Low.Y >= 100. * Pier.min_y - .01 && High.Y <= 100. * Pier.max_y + .01;
            }));
    }
    return !HasAnyErrors();
}
#endif
