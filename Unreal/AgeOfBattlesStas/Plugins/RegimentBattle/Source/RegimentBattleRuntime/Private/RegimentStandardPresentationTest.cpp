#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentAncientFigures.h"
#include "RegimentStandardPresentation.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "StaticMeshResources.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentNapoleonicStandardTest, "RegimentBattle.Presentation.NapoleonicStandards",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentNapoleonicStandardTest::RunTest(const FString&)
{
    using E = ERegimentFieldStandard;
    using M = ERegimentAncientMaterial;
    TestTrue(TEXT("Russian Napoleonic standards have their own design"),
        RegimentFieldStandard(TEXT("napoleonic"), TEXT("russia")) == E::Russian);
    TestTrue(TEXT("French Napoleonic standards have their own design"),
        RegimentFieldStandard(TEXT("napoleonic"), TEXT("france")) == E::French);
    TestTrue(TEXT("Earlier French factions keep their existing standards"),
        RegimentFieldStandard(TEXT("renaissance"), TEXT("france")) == E::Generic);
    TestTrue(TEXT("Livonian standard uses the order's own paint scheme"),
        RegimentFieldStandard(TEXT("high_medieval"), TEXT("livonian_order")) == E::Livonian);

    auto* Basic = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    if (!TestNotNull(TEXT("The stock figure materials are available"), Basic))
        return false;
    for (const auto Style : {E::Russian, E::French})
    {
        const auto Cloth = BuildRegimentFieldStandard(Style);
        const auto Fallen = BuildRegimentFieldStandard(Style, true);
        TestTrue(TEXT("The full cloth starts at the hoist and spans more than a metre"),
            Cloth.Bounds.IsValid && FMath::Abs(Cloth.Bounds.Min.X) < 4. &&
            Cloth.Bounds.Max.X > 106. && Cloth.Bounds.GetSize().Z >= 84.);
        TestTrue(TEXT("The fallen kit includes the same cloth and a longer pole"),
            Fallen.Parts.Num() > Cloth.Parts.Num() && Fallen.Bounds.Min.Z < -100.);
        TSet<M> Palette;
        for (const auto& Part : Cloth.Parts)
            Palette.Add(Part.Material);
        TestTrue(TEXT("The cloth combines a light field and gold trim"), Palette.Contains(M::Ivory) && Palette.Contains(M::Bronze));
        TestTrue(TEXT("Russia and France use distinct fields"),
            Style == E::Russian ? Palette.Contains(M::Green) && !Palette.Contains(M::Navy)
                : Palette.Contains(M::Navy) && Palette.Contains(M::Scarlet) && !Palette.Contains(M::Green));
        int32 PaintSlot = INDEX_NONE;
        auto* Mesh = MakeRegimentAncientMesh(*GetTransientPackage(), Cloth, Basic, PaintSlot);
        if (!TestNotNull(TEXT("The same patterned flag builds as an instanced static mesh"), Mesh))
            return false;
        const auto& Lod = Mesh->GetRenderData()->LODResources[0];
        TestTrue(TEXT("Each flag stays within the small reusable model budget"),
            Lod.Sections.Num() >= 3 && Lod.Sections.Num() <= 7 && Lod.GetNumTriangles() < 1500);
        TestEqual(TEXT("Team color fallback cannot wash out the historical pattern"), PaintSlot, INDEX_NONE);
    }
    const auto Generic = BuildRegimentFieldStandard(E::Generic);
    TestTrue(TEXT("Standard bearers in other factions carry a full cloth painted in their own colors"),
        Generic.Bounds.GetSize().X >= RegimentStandardClothWidth &&
        Generic.Parts.ContainsByPredicate([](const auto& Part) { return Part.Material == M::Paint; }));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFantasyStandardTest, "RegimentBattle.Presentation.FantasyStandards",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFantasyStandardTest::RunTest(const FString&)
{
    TSet<ERegimentFieldStandard> Styles;
    for (const TCHAR* Faction : {TEXT("humans"), TEXT("undead"), TEXT("orcs"), TEXT("elves")})
    {
        const auto Style = RegimentFieldStandard(TEXT("magical_medieval"), Faction);
        Styles.Add(Style);
        const auto Emblem = BuildRegimentFieldStandard(Style);
        const auto Fallen = BuildRegimentFieldStandard(Style, true);
        TestTrue(TEXT("Fantasy standard has visible geometry and a matching dropped pole"),
            Emblem.Parts.Num() >= 4 && Fallen.Parts.Num() > Emblem.Parts.Num() && Fallen.Bounds.Min.Z < -100.);
    }
    TestEqual(TEXT("Each fantasy faction selects its own standard"), Styles.Num(), 4);
    const auto Signum = BuildRegimentFieldStandard(RegimentFieldStandard(TEXT("magical_medieval"), TEXT("undead")));
    TestTrue(TEXT("The signum has a narrow, upright profile centered on its shaft"),
        Signum.Bounds.Min.X < 0 && Signum.Bounds.GetSize().X < 55. &&
        Signum.Bounds.GetSize().Z > Signum.Bounds.GetSize().X * 1.5);
    TestFalse(TEXT("The signum is rigid"), RegimentFieldStandardFlutters(ERegimentFieldStandard::Signum));
    TestFalse(TEXT("The orc totem stays aligned with its shaft"),
        RegimentFieldStandardFlutters(ERegimentFieldStandard::OrcTotem));
    const auto Pennant = BuildRegimentFieldStandard(ERegimentFieldStandard::Elven);
    TestTrue(TEXT("The elven finials extend the pennant past a conventional flag"),
        Pennant.Bounds.GetSize().X > RegimentStandardClothWidth && Pennant.Bounds.GetSize().Z < RegimentStandardClothHeight);
    return !HasAnyErrors();
}
#endif
