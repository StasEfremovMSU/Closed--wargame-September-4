#include "RegimentMedievalKit.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMedievalKitTest, "RegimentBattle.Presentation.MedievalKit.Layout",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMedievalKitTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    const auto Ground = [](const FVector2D& P) { return .13 * P.X - .16 * P.Y; };
    for (const T Terrain : {T::Hastings, T::Kalka, T::Dorylaeum, T::Peipus, T::Bouvines, T::StirlingBridge,
                            T::Cannae, T::Fraustadt})
    {
        const bool bLake = Terrain == T::Peipus;
        const bool bRiver = Terrain == T::Dorylaeum || Terrain == T::Kalka;
        const battle::MarchField Field = Terrain == T::Hastings ? battle::MarchField{765, 495} :
            Terrain == T::Kalka ? battle::MarchField{765, 480} : battle::MarchField{735, 480};
        const FVector2D Half(100. * Field.HalfWidth(), 100. * Field.HalfHeight());
        const auto Areas = battle::MarchTerrainAreas(Terrain, Field);
        const auto Make = [&](bool bExterior)
        {
            FRegimentFieldScenery Scene;
            if (bExterior)
                RegimentMedievalKit::DressHorizon(Scene, Terrain, Half, Ground);
            else
                RegimentMedievalKit::DressField(Scene, Terrain, Half, Areas, Ground, true, true);
            return Scene;
        };
        if (bLake || bRiver)
        {
            FRegimentFieldScenery Fallback;
            RegimentMedievalKit::DressField(Fallback, Terrain, Half, Areas, Ground, false, false);
            TestTrue(TEXT("Fallback keeps bank vegetation"), Fallback.Instances.Contains(TEXT("Sedge")));
            for (const auto& Entry : Fallback.Instances)
                for (const auto& Instance : Entry.Value)
                {
                    const FVector P = Instance.GetLocation();
                    TestTrue(TEXT("Clear fallback water and ice"),
                        bLake ? P.Y < -220. : FMath::Abs(P.X) > 500.);
                }
        }
        for (const bool bExterior : {false, true})
        {
            const auto Layout = Make(bExterior);
            TestTrue(TEXT("Scenery adds no simulation cover"), Layout.ScreenCover.empty());
            if (!bRiver && !bLake && Terrain != T::Hastings)
            {
                TestTrue(TEXT("Other eras and maps unchanged"), Layout.Instances.IsEmpty());
                continue;
            }
            const auto Repeat = Make(bExterior);
            TestFalse(TEXT("Regional groups present"), Layout.Instances.IsEmpty());
            int32 Total = 0;
            for (const auto& Entry : Layout.Instances)
            {
                const auto* Copy = Repeat.Instances.Find(Entry.Key);
                if (!Copy || Copy->Num() != Entry.Value.Num())
                {
                    AddError(TEXT("Non-repeatable mesh population"));
                    continue;
                }
                Total += Entry.Value.Num();
                for (int32 I = 0; I < Entry.Value.Num(); ++I)
                {
                    const auto& Instance = Entry.Value[I];
                    const FVector P = Instance.GetLocation();
                    TestTrue(TEXT("Deterministic placement"), Instance.Equals((*Copy)[I]));
                    TestTrue(TEXT("Ground contact"), P.Z <= Ground(FVector2D(P)));
                    TestTrue(TEXT("Field and exterior separated"),
                        bExterior == (FMath::Abs(P.X) > Half.X || FMath::Abs(P.Y) > Half.Y));
                    if (bLake)
                    {
                        const double Shore = 2. * Half.Y * (.002 + .027 * FMath::Sin(P.X * .00013) +
                            .008 * FMath::Sin(P.X * .00041));
                        TestTrue(TEXT("Landward of first ice"), P.Y < Shore);
                    }
                    if (Terrain == T::Hastings && !bExterior)
                        TestTrue(TEXT("Unobstructed crest and approaches"), FMath::Abs(P.Y) > Half.Y * .5);
                    if (bRiver && FMath::Abs(P.X) < 2800.)
                        for (const auto& Ford : battle::MarchCrossingsFor(Terrain))
                            TestTrue(TEXT("No obstructions at fords"), FMath::Abs(P.Y - Ford.y * 100.) > Ford.half_width * 100.);
                }
            }
            TestTrue(TEXT("Bounded population"), Total < 1000);
            if (bExterior)
                continue;
            if (Terrain == T::Hastings)
                TestTrue(TEXT("Woods above marshes"), Layout.Instances.Contains(TEXT("WoodEdgeSparse")) &&
                    Layout.Instances.Contains(TEXT("Sedge")));
            if (Terrain == T::Dorylaeum)
                TestTrue(TEXT("Rocky scrub"), Layout.Instances.Contains(TEXT("FieldBoulder")) &&
                    Layout.Instances.Contains(TEXT("DryThorn")));
            if (Terrain == T::Kalka)
                TestTrue(TEXT("Thickets against meadow"), Layout.Instances.Contains(TEXT("HazelShrub")) &&
                    Layout.Instances.Contains(TEXT("MeadowTuft")));
            if (bLake)
                TestTrue(TEXT("Snow and rushes"), Layout.Instances.Contains(TEXT("Snowbank")) &&
                    Layout.Instances.Contains(TEXT("Sedge")));
            if (bRiver)
                for (double Side : {-1., 1.})
                {
                    const auto* Willows = Layout.Instances.Find(TEXT("BankWillow"));
                    TestTrue(TEXT("Willows on both river margins"), Willows && Willows->ContainsByPredicate(
                        [Side](const FTransform& Instance)
                        {
                            const double X = Side * Instance.GetLocation().X;
                            return X > 500. && X < 2000.;
                        }));
                }
        }
    }
    return !HasAnyErrors();
}
#endif
