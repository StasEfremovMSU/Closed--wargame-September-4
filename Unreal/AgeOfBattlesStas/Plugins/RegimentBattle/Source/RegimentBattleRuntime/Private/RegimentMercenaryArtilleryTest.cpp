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
    using M = ERegimentAncientMaterial;
    using S = ERegimentHistoricalFigure;
    const TCHAR* Keys[] = { TEXT("berserker_dual_swords"), TEXT("berserker_sword_shield"), TEXT("berserker_dual_axes"),
        TEXT("berserker_axe_shield"), TEXT("berserker_greatsword"), TEXT("royal_artillery_crew"),
        TEXT("grave_artillery_crew"), TEXT("orc_artillery_crew"), TEXT("elf_artillery_crew") };
    TSet<uint8> Unique;
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Keys); ++Index)
    {
        const auto Style = RegimentHistoricalProfile(Keys[Index]);
        TestTrue(Keys[Index], Style != S::None);
        Unique.Add(uint8(Style));
        const auto Weapon = Index < 5 ? BuildRegimentFantasyWeapon(Style) : FRegimentAncientFigure{};
        for (const bool Proxy : {false, true})
        {
            const auto Figure = Proxy ? BuildRegimentHistoricalProxy(Style) : BuildRegimentHistoricalDress(Style);
            TestTrue(TEXT("A complete head and two feet"), Figure.Bounds.Max.Z > 150 && Figure.Bounds.Min.Z < 6);
            const auto Left = RegimentHistoricalDressSegment(Figure, A::LeftForearm);
            if (Style == S::BerserkerDualAxes && !Proxy)
                TestEqual(TEXT("The animated Wild Boar dress leaves both axe props to the hand rig"), Figure.Count(F::OffhandEquipment), 0);
            else if (Index < 4)
                TestTrue(TEXT("Off-hand equipment follows the left forearm"), Left.Count(F::OffhandEquipment) > 0);
            if (Style == S::BerserkerDualAxes && Proxy)
            {
                const auto* LeftShaft = Left.Parts.FindByPredicate([](const auto& Piece) {
                    return Piece.Feature == F::OffhandEquipment && Piece.Material == M::Wood;
                });
                const auto* LeftBlade = Left.Parts.FindByPredicate([](const auto& Piece) {
                    return Piece.Feature == F::OffhandEquipment && Piece.Material == M::Iron;
                });
                const auto* RightShaft = Weapon.Parts.FindByPredicate([](const auto& Piece) { return Piece.Material == M::Wood; });
                const auto* RightBlade = Weapon.Parts.FindByPredicate([](const auto& Piece) { return Piece.Material == M::Iron; });
                if (TestNotNull(TEXT("The proxy left axe has a shaft"), LeftShaft) &&
                    TestNotNull(TEXT("The proxy left axe has a blade"), LeftBlade) &&
                    TestNotNull(TEXT("The separate right axe has a shaft"), RightShaft) &&
                    TestNotNull(TEXT("The separate right axe has a blade"), RightBlade))
                {
                    const FVector LeftEdge = LeftBlade->Transform.GetLocation() - LeftShaft->Transform.GetLocation();
                    const FVector RightEdge = RightBlade->Transform.GetLocation() - RightShaft->Transform.GetLocation();
                    const FQuat Carry = RegimentDualAxePose(0., false).GetRotation();
                    TestTrue(TEXT("The proxy axes point the same way"), LeftEdge.Equals(Carry.RotateVector(RightEdge), .1));
                }
            }
            const bool HasShield = Left.Parts.ContainsByPredicate([](const FRegimentAncientPart& Piece) {
                return Piece.Feature == F::OffhandEquipment && Piece.Primitive == ERegimentAncientPrimitive::Ring;
            });
            TestEqual(TEXT("Only shield kits carry an iron-rimmed shield"), HasShield, Index == 1 || Index == 3);
            if (Index == 7) TestEqual(TEXT("Orc crew has two tusks"), Figure.Count(F::Tusk), 2);
            if (Index == 8) TestEqual(TEXT("Elf crew has two pointed ears"), Figure.Count(F::Ear), 2);
            if (Index >= 5)
            {
                TestTrue(TEXT("Every operator holds a service tool"), Figure.Count(F::ServiceTool) > 0);
                TestTrue(TEXT("The crew keeps a square face in both detail levels"), Figure.Parts.ContainsByPredicate(
                    [](const auto& Piece)
                    {
                        return Piece.Anchor == A::Head && Piece.Primitive == ERegimentAncientPrimitive::BeveledBlock &&
                            Piece.Transform.GetLocation().Equals(FVector(2, 0, 147), .01);
                    }));
            }
        }
        if (Index < 5)
        {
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
