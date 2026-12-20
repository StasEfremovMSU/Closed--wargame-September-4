#include "RegimentMedievalKit.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentLateMedievalKitTest, "RegimentBattle.Presentation.LateMedievalKit.Layout",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentLateMedievalKitTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    using Feature = battle::TerrainFeature;
    struct FSite
    {
        T Terrain;
        const TCHAR* Name;
        battle::MarchField Field;
        const TCHAR* Accent;
        const TCHAR* Companion;
    };
    const FSite Sites[] = {
        {T::Crecy, TEXT("Crecy"), {735, 480}, TEXT("FieldFlints"), TEXT("WoodEdgeSparse")},
        {T::Grunwald, TEXT("Grunwald"), {765, 510}, TEXT("WoodEdgeSparse"), TEXT("MeadowTuft")},
        {T::Agincourt, TEXT("Agincourt"), {705, 425}, TEXT("WoodEdgeSparse"), TEXT("Sedge")},
        {T::Patay, TEXT("Patay"), {765, 480}, TEXT("DryThorn"), TEXT("ShaleChips")},
        {T::Castillon, TEXT("Castillon"), {765, 510}, TEXT("Sedge"), TEXT("RiverPebbles")},
        {T::Bosworth, TEXT("Bosworth"), {790, 510}, TEXT("Sedge"), TEXT("MeadowTuft")},
        {T::Bouvines, TEXT("Bouvines"), {735, 480}, nullptr, nullptr},
        {T::Fraustadt, TEXT("Fraustadt"), {735, 480}, nullptr, nullptr},
    };
    const auto Ground = [](const FVector2D& P) { return .08 * P.X - .06 * P.Y; };
    for (const FSite& Site : Sites)
    {
        const FVector2D Half(100. * Site.Field.HalfWidth(), 100. * Site.Field.HalfHeight());
        const auto Areas = battle::MarchTerrainAreas(Site.Terrain, Site.Field);
        FRegimentFieldScenery PaintedExterior;
        RegimentMedievalKit::DressHorizon(PaintedExterior, Site.Terrain, Half, Ground, false);
        TestTrue(FString(Site.Name) + TEXT(" painted terrain keeps its exterior"), PaintedExterior.Instances.IsEmpty());
        const auto Make = [&](bool bExterior)
        {
            FRegimentFieldScenery Layout;
            if (bExterior)
                RegimentMedievalKit::DressHorizon(Layout, Site.Terrain, Half, Ground);
            else
                RegimentMedievalKit::DressField(Layout, Site.Terrain, Half, Areas, Ground, false, false);
            return Layout;
        };
        for (const bool bExterior : {false, true})
        {
            const auto Layout = Make(bExterior);
            const FString Scope = FString::Printf(TEXT("%s %s"), Site.Name, bExterior ? TEXT("exterior") : TEXT("field"));
            TestTrue(Scope + TEXT(" adds no gameplay cover"), Layout.ScreenCover.empty());
            if (!Site.Accent)
            {
                TestTrue(Scope + TEXT(" receives no late medieval additions"), Layout.Instances.IsEmpty());
                continue;
            }
            if (!bExterior)
            {
                TestTrue(Scope + TEXT(" has its landmark vegetation or stones"), Layout.Instances.Contains(FName(Site.Accent)));
                TestTrue(Scope + TEXT(" has its secondary ground detail"), Layout.Instances.Contains(FName(Site.Companion)));
            }
            const auto Repeat = Make(bExterior);
            int32 Total = 0;
            for (const auto& Entry : Layout.Instances)
            {
                Total += Entry.Value.Num();
                const auto* Copy = Repeat.Instances.Find(Entry.Key);
                const bool bHasEqualCount = Copy && Copy->Num() == Entry.Value.Num();
                TestTrue(Scope + TEXT(" repeats mesh population"), bHasEqualCount);
                if (!bHasEqualCount)
                    continue;
                bool bRepeatable = true;
                bool bGrounded = true;
                bool bCorrectBounds = true;
                bool bClearRoutes = true;
                for (int32 I = 0; I < Entry.Value.Num(); ++I)
                {
                    const FTransform& Instance = Entry.Value[I];
                    const FVector P = Instance.GetLocation();
                    const FVector2D XY(P.X, P.Y);
                    bRepeatable &= Instance.Equals((*Copy)[I]);
                    bGrounded &= P.Z <= Ground(XY) && P.Z > Ground(XY) - 200.;
                    bCorrectBounds &= bExterior == (FMath::Abs(P.X) > Half.X || FMath::Abs(P.Y) > Half.Y);
                    if (bExterior)
                        continue;
                    if ((Site.Terrain == T::Agincourt || Site.Terrain == T::Grunwald) &&
                        Entry.Key == TEXT("WoodEdgeSparse"))
                        bClearRoutes &= FMath::Abs(P.Y) > .45 * Half.Y;
                    if (Site.Terrain == T::Castillon && P.Y >= .32 * Half.Y && P.Y <= .53 * Half.Y)
                    {
                        // The surveyed join reaches east of the authored rectangle and curves back inland.
                        bClearRoutes &= P.X > -.708 * Half.X || P.X < -.82 * Half.X;
                    }
                    for (const auto& Area : Areas)
                    {
                        if (Area.feature != Feature::Road && Area.feature != Feature::River &&
                            Area.feature != Feature::RedoubtRamp)
                            continue;
                        bClearRoutes &= P.X < Area.min_x * 100. || P.X > Area.max_x * 100. ||
                            P.Y < Area.min_y * 100. || P.Y > Area.max_y * 100.;
                    }
                }
                TestTrue(Scope + TEXT(" placement is deterministic"), bRepeatable);
                TestTrue(Scope + TEXT(" props contact sampled ground"), bGrounded);
                TestTrue(Scope + TEXT(" props remain in their intended bounds"), bCorrectBounds);
                TestTrue(Scope + TEXT(" travel lanes and water remain clear"), bClearRoutes);
            }
            TestTrue(Scope + TEXT(" has a bounded visible population"), Total >= 40 && Total < 900);
            if (!bExterior && (Site.Terrain == T::Agincourt || Site.Terrain == T::Grunwald))
            {
                const auto* Woods = Layout.Instances.Find(TEXT("WoodEdgeSparse"));
                for (const double Side : {-1., 1.})
                    TestTrue(Scope + TEXT(" has a woodland mass on each flank"), Woods && Woods->ContainsByPredicate(
                        [Side, Half](const FTransform& Instance) { return Side * Instance.GetLocation().Y > .45 * Half.Y; }));
            }
        }
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentLateMedievalHorizonTest, "RegimentBattle.Presentation.LateMedievalKit.Horizon",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentLateMedievalHorizonTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    struct FSite
    {
        T Terrain;
        const TCHAR* Name;
        bool bHasHills;
    };
    const FSite Sites[] = {
        {T::Agincourt, TEXT("Agincourt"), false},
        {T::Grunwald, TEXT("Grunwald"), false},
        {T::Jena, TEXT("Jena"), true},
        {T::Sekigahara, TEXT("Sekigahara"), false},
    };
    for (const FSite& Site : Sites)
    {
        FRegimentFieldScenery Layout;
        Layout.Horizon(Site.Terrain, {37000., 24000.},
            [](const FVector2D&) { return 0.; }, [](const FVector2D&) { return false; });
        for (const FName Mesh : {FName(TEXT("Ridge")), FName(TEXT("Saddle"))})
        {
            TestEqual(FString::Printf(TEXT("%s keeps its intended %s landmark"), Site.Name, *Mesh.ToString()),
                Layout.Instances.Contains(Mesh), Site.bHasHills);
        }
    }
    return !HasAnyErrors();
}
#endif
