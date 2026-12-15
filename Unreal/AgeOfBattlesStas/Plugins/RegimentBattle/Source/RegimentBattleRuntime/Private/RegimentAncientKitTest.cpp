#include "RegimentAncientKit.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAncientKitTest, "RegimentBattle.Presentation.AncientKit.Layout",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAncientKitTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    constexpr battle::MarchField Field{765, 510};
    const FVector2D Half(38250., 25500.);
    const auto Flat = [](const FVector2D&) { return 0.; };
    const auto Make = [&](T Terrain)
    {
        FRegimentFieldScenery Layout;
        const auto Areas = battle::MarchTerrainAreas(Terrain, Field);
        RegimentAncientKit::DressField(Layout, Terrain, Half, Areas, Flat, true);
        return Layout;
    };
    for (const T Terrain : {T::Granicus, T::Hydaspes, T::Cannae, T::Gaugamela, T::Chaeronea, T::Thermopylae,
                            T::Alesia, T::Palaepaphos, T::Hastings, T::Issus})
    {
        auto Layout = Make(Terrain);
        const auto Repeat = Make(Terrain);
        const bool bOther = Terrain == T::Hastings || Terrain == T::Issus;
        const bool bDry = Terrain == T::Gaugamela || Terrain == T::Cannae;
        const bool bRiver = Terrain == T::Granicus || Terrain == T::Hydaspes;
        int32 Count = 0;
        for (const auto& Entry : Layout.Instances)
        {
            const auto* Copy = Repeat.Instances.Find(Entry.Key);
            if (!TestTrue(TEXT("Repeatable mesh counts"), Copy && Copy->Num() == Entry.Value.Num()))
                continue;
            Count += Entry.Value.Num();
            for (int32 I = 0; I < Entry.Value.Num(); ++I)
            {
                const auto& Transform = Entry.Value[I];
                const FVector P = Transform.GetLocation();
                TestTrue(TEXT("Deterministic transforms"), Transform.Equals((*Copy)[I]));
                TestTrue(TEXT("Field bounds"), FMath::Abs(P.X) <= Half.X && FMath::Abs(P.Y) <= Half.Y);
                if (bDry)
                    TestTrue(TEXT("The battle lane stays clear"), FMath::Abs(P.Y) > .55 * Half.Y);
                if (Terrain == T::Hydaspes)
                    TestTrue(TEXT("Floodplain dressing stays at the river"), P.Y > .56 * Half.Y && P.Y < .94 * Half.Y);
                if (Terrain == T::Granicus && Entry.Key != TEXT("RiverPebbles") && Entry.Key != TEXT("ShaleChips"))
                    for (const auto& Ford : battle::MarchCrossingsFor(Terrain))
                        TestTrue(TEXT("No bluff or vegetation across a ford"),
                            FMath::Abs(P.Y - Ford.y * 100.) >= Ford.half_width * 100.);
            }
        }
        if (bRiver)
            TestTrue(TEXT("Reused willow and sedge"), Layout.Instances.Contains(TEXT("BankWillow")) &&
                Layout.Instances.Contains(TEXT("Sedge")));
        if (bDry)
            TestTrue(TEXT("Reused dry scrub and shale"), Layout.Instances.Contains(TEXT("DryThorn")) &&
                Layout.Instances.Contains(TEXT("ShaleChips")));
        if (Terrain == T::Hydaspes)
            TestFalse(TEXT("No invented ford"), Layout.Instances.Contains(TEXT("Ford")));
        if (Terrain == T::Granicus)
            for (const auto& Ford : battle::MarchCrossingsFor(Terrain))
                for (const double Side : {-1., 1.})
                {
                    const auto* Pebbles = Layout.Instances.Find(TEXT("RiverPebbles"));
                    TestTrue(TEXT("Both lips of every ford have gravel"), Pebbles && Pebbles->ContainsByPredicate(
                        [&](const FTransform& Instance)
                        {
                            const FVector P = Instance.GetLocation();
                            return P.X * Side > 0. && P.X * Side < 700. && FMath::Abs(P.Y - Ford.y * 100.) < 400.;
                        }));
                }
        RegimentAncientKit::DressHorizon(Layout, Terrain, Half, Flat);
        int32 Total = 0;
        for (const auto& Entry : Layout.Instances)
            Total += Entry.Value.Num();
        TestTrue(TEXT("Only selected maps gain a horizon"), bOther ? Total == 0 : Total > Count && Total <= 1000);
        TestTrue(TEXT("Purely decorative additions"), Layout.ScreenCover.empty());
    }
    // Stock Thermopylae has a material inlet displaced from the rectangular water zones.
    constexpr battle::MarchField Coast{735, 455};
    FRegimentFieldScenery Beach;
    const auto Reaches = battle::MarchTerrainAreas(T::Thermopylae, Coast);
    RegimentAncientKit::DressField(Beach, T::Thermopylae, {36750., 22750.}, Reaches, Flat, false);
    TestFalse(TEXT("Coastal rocks remain visible"), Beach.Instances.IsEmpty());
    for (const auto& Entry : Beach.Instances)
        for (const FTransform& Instance : Entry.Value)
        {
            const FVector P = Instance.GetLocation();
            const double Inlet = (P.X / 73500. - .051) / .131;
            const double Shore = 45500. * (-.247 + .043 * FMath::Exp(-Inlet * Inlet) +
                .005 * FMath::Sin(P.X * .00029) + .002 * FMath::Sin(P.X * .00115));
            TestTrue(TEXT("Rock footprint clears the inlet and water blend"),
                P.Y - 110. * Instance.GetScale3D().X > Shore + 227.5);
        }

    auto Banks = Make(T::Granicus);
    Banks.Horizon(T::Granicus, Half, Flat, [](const FVector2D&) { return false; });
    TestFalse(TEXT("No open-backed bluff on the banks or river mouth"), Banks.Instances.Contains(TEXT("RiverBluff")));

    const auto Slope = [](const FVector2D& P) { return .13 * P.X - .18 * P.Y; };
    FRegimentFieldScenery Ridge;
    RegimentAncientKit::DressHorizon(Ridge, T::Alesia, Half, Slope);
    TestTrue(TEXT("The wooded ridge has small stands"), Ridge.Instances.Contains(TEXT("WoodEdgeSparse")));
    for (const auto& Entry : Ridge.Instances)
        for (const auto& Instance : Entry.Value)
        {
            const FVector P = Instance.GetLocation();
            TestTrue(TEXT("Outcrops and trees are rooted beyond the playable area"),
                FMath::Abs(P.Y) > Half.Y && P.Z <= Slope(FVector2D(P)));
            if (Entry.Key == TEXT("WoodEdgeSparse"))
                for (const FVector Root : {FVector(-250., -65., 0.), FVector(190., 45., 0.)})
                {
                    const FVector Foot = Instance.TransformPosition(Root);
                    TestTrue(TEXT("Both trunks reach sloped terrain"), Foot.Z <= Slope(FVector2D(Foot)));
                }
        }
    return !HasAnyErrors();
}
#endif
