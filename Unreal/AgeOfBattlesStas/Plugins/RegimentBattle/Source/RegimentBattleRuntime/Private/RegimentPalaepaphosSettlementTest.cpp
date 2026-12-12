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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPalaepaphosGateCourtTest, "RegimentBattle.Presentation.PalaepaphosGateCourt",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FPalaepaphosGateCourtTest::RunTest(const FString&)
{
    constexpr auto Map = battle::MarchTerrain::Palaepaphos;
    const battle::MarchField Field{200, 122};
    const auto Fort = battle::MarchFortressLayout(Field, Map);
    const auto Areas = battle::MarchTerrainAreas(Map, Field);
    const auto Court = battle::ActivePalaepaphosCourt(Fort, Areas);
    if (!TestTrue(TEXT("The mission contains the simulated gate court"), Court.has_value()))
        return false;
    FRegimentFieldScenery Layout;
    Layout.Fortress(Fort);
    TestTrue(TEXT("Only the moving gate parts are mounted in the new masonry"), Layout.bSeparateGateMechanism);
    const auto Segments = battle::MarchFortressSegments(Fort);
    const auto CheckPanel = [&](const TOptional<FTransform>& Panel, int32 Segment, battle::SiegeSegmentKind Kind,
        battle::Vec3 Expected)
    {
        if (!TestTrue(TEXT("Each gate panel has its own live siege segment"),
            Panel.IsSet() && Segment >= 0 && std::size_t(Segment) < Segments.size()))
            return;
        TestEqual(TEXT("The panel tracks the matching gate"), Segments[Segment].kind, Kind);
        const auto Center = Panel->GetTranslation();
        const auto& Bounds = Segments[Segment].bounds;
        TestTrue(TEXT("The panel spans its own opening"),
            Center.Equals(FVector(100. * Expected.x, 100. * Expected.y, 100. * Expected.z), .01) &&
            FMath::IsNearlyEqual(Center.X, 50. * (Bounds.min_x + Bounds.max_x), .01) &&
            FMath::IsNearlyEqual(Center.Y, 50. * (Bounds.min_y + Bounds.max_y), .01));
    };
    CheckPanel(Layout.FortressGatehouse, Layout.FortressGateSegment, battle::SiegeSegmentKind::Gate,
        Court->Point(2.5f, 5.75f));
    CheckPanel(Layout.FortressOuterGatehouse, Layout.FortressOuterGateSegment, battle::SiegeSegmentKind::OuterGate,
        Court->Point(-2.5f, -4.95f));
    TestEqual(TEXT("Both adjoining wall sections are plain"), Layout.FortressPlainWallSegments.Num(), 2);
    TestEqual(TEXT("The court is centered on the west curtain"), Court->center.x, Fort.center.x - Fort.half_width);
    const auto Gate = Layout.Instances.Find(TEXT("AntiqueFortress/FortGateBent"));
    if (!TestTrue(TEXT("Exactly one gate court is placed on the playable field"), Gate && Gate->Num() == 1))
        return false;
    const auto Free = [&](battle::Vec3 P) {
        return std::ranges::none_of(Areas, [&](const auto& Area) {
            return battle::TerrainBlocksMovement(Area) && battle::TerrainAreaOverlaps(Area, {P, 0.f}, .32f, .32f);
        });
    };
    TestFalse(TEXT("The outer panel closes the entrance"), Free(Court->Point(-2.5f, -4.95f)));
    TestFalse(TEXT("The inner panel closes the exit"), Free(Court->Point(2.5f, 5.75f)));
    // Trace a figure down the two aisles up to (and across) each panel.
    for (const float Along : {-2.5f, 2.5f})
        for (int32 I = 0; I <= 30; ++I)
        {
            const float Inward = FMath::Sign(Along) * .24f * I;
            const float Door = Along < 0.f ? -4.95f : 5.75f;
            if (FMath::Abs(Inward - Door) <= .2f + .32f / Court->scale)
                continue;
            const auto World = (*Gate)[0].TransformPosition(FVector(100. * Along, -100. * Inward, 0.)) / 100.;
            TestTrue(TEXT("Rendered passage agrees with the movement footprint"),
                Free({float(World.X), float(World.Y), 0.f}));
        }
    for (int32 I = -10; I <= 10; ++I)
        TestTrue(TEXT("The cross passage allows the turn"), Free(Court->Point(.25f * I, 0.f)));
    TestFalse(TEXT("The rear pier blocks a straight continuation"), Free(Court->Point(-2.5f, 5.f)));
    TestFalse(TEXT("The ordinary fortress has no inner court"), battle::MarchPalaepaphosCourt(battle::MarchFortressLayout()).has_value());
    TestFalse(TEXT("Original snapshots keep their straight gate approach"), battle::ActivePalaepaphosCourt(Fort, {}).has_value());
    return !HasAnyErrors();
}
#endif
