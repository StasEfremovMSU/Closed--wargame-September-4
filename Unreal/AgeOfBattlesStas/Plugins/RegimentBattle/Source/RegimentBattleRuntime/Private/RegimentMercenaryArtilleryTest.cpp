#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Containers/Set.h"
#include "RegimentAncientFigures.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMercenaryArtilleryTest, "RegimentBattle.Graphics.MercenaryArtillery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMercenaryArtilleryTest::RunTest(const FString&)
{
    using F = ERegimentAncientFeature;
    using A = ERegimentFigureAnchor;
    const TCHAR* Keys[] = { TEXT("berserker_dual_swords"), TEXT("berserker_sword_shield"), TEXT("berserker_dual_axes"),
        TEXT("berserker_axe_shield"), TEXT("berserker_greatsword"), TEXT("royal_artillery_crew"),
        TEXT("grave_artillery_crew"), TEXT("orc_artillery_crew"), TEXT("elf_artillery_crew") };
    TSet<uint8> Unique;
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Keys); ++Index)
    {
        const auto Style = RegimentHistoricalProfile(Keys[Index]);
        TestTrue(Keys[Index], Style != ERegimentHistoricalFigure::None);
        Unique.Add(uint8(Style));
        for (const bool Proxy : {false, true})
        {
            const auto Figure = Proxy ? BuildRegimentHistoricalProxy(Style) : BuildRegimentHistoricalDress(Style);
            TestTrue(TEXT("A complete head and two feet"), Figure.Bounds.Max.Z > 150 && Figure.Bounds.Min.Z < 6);
            const auto Left = RegimentHistoricalDressSegment(Figure, A::LeftForearm);
            if (Index < 4)
                TestTrue(TEXT("Off-hand equipment follows the left forearm"), Left.Count(F::OffhandEquipment) > 0);
            const bool HasShield = Left.Parts.ContainsByPredicate([](const FRegimentAncientPart& Piece) {
                return Piece.Feature == F::OffhandEquipment && Piece.Primitive == ERegimentAncientPrimitive::Ring;
            });
            TestEqual(TEXT("Only shield kits carry an iron-rimmed shield"), HasShield, Index == 1 || Index == 3);
            if (Index == 7) TestEqual(TEXT("Orc crew has two tusks"), Figure.Count(F::Tusk), 2);
            if (Index == 8) TestEqual(TEXT("Elf crew has two pointed ears"), Figure.Count(F::Ear), 2);
            if (Index >= 5)
                TestTrue(TEXT("Every operator holds a service tool"), Figure.Count(F::ServiceTool) > 0);
        }
        if (Index < 5)
        {
            const auto Weapon = BuildRegimentFantasyWeapon(Style);
            TestTrue(TEXT("Primary weapon has a grip and head"), Weapon.Parts.Num() >= 4);
            if (Index == 4)
                TestTrue(TEXT("Long grip and extended blade"), Weapon.Bounds.Min.Z < -18 && Weapon.Bounds.Max.Z > 100);
        }
    }
    TestEqual(TEXT("Nine independent profiles"), Unique.Num(), 9);
    const auto Hull = BuildRegimentElfTimeSkiff();
    TestTrue(TEXT("Raised prow and keel distinguish the flying hull"), Hull.Bounds.Max.Z > 37 && Hull.Bounds.Min.Z < -30);
    return true;
}
#endif
