#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentFantasyCreatures.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFantasyCreatureGeometryTest, "RegimentBattle.Presentation.FantasyCreatureGeometry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFantasyCreatureGeometryTest::RunTest(const FString& Parameters)
{
    using C = ERegimentFantasyCreature;
    using P = ERegimentAncientPrimitive;
    using F = ERegimentAncientFeature;
    for (bool bProxy : {false, true})
    {
        const auto Fire = BuildRegimentFantasyCreature(C::FireDragon, bProxy);
        const auto Ice = BuildRegimentFantasyCreature(C::IceDragon, bProxy);
        TestEqual(TEXT("Elemental dragons share the same parts"), Fire.Parts.Num(), Ice.Parts.Num());
        int32 Wings = 0;
        int32 PaletteChanges = 0;
        for (int32 I = 0; I < FMath::Min(Fire.Parts.Num(), Ice.Parts.Num()); ++I)
        {
            const auto& A = Fire.Parts[I];
            const auto& B = Ice.Parts[I];
            TestTrue(TEXT("Dragon primitive and placement match"), A.Primitive == B.Primitive && A.Transform.Equals(B.Transform));
            Wings += A.Primitive == P::BatMembrane;
            PaletteChanges += A.Material != B.Material;
        }
        TestEqual(TEXT("Two scalloped membranes span the dragon"), Wings, 2);
        TestTrue(TEXT("The elemental palettes cover most visible pieces"), PaletteChanges > Fire.Parts.Num() / 2);
        TestTrue(TEXT("Both wings project beyond the body"), Fire.Bounds.GetSize().Y > 1120.);
        const auto Lizard = BuildRegimentFantasyCreature(C::OrcSiegeLizard, bProxy);
        TestTrue(TEXT("Siege lizard releases from aft tail cradle"), RegimentFantasyCreatureMuzzle(C::OrcSiegeLizard).X < -160.);
        TestEqual(TEXT("A seated orc drives the siege lizard"), Lizard.Count(F::Driver), 1);
        TestEqual(TEXT("The beast throws stones without a mounted bow"), Lizard.Count(F::BowArm), 0);
        for (const auto Creature : {C::FireDragon, C::IceDragon, C::OrcSiegeLizard})
        {
            const auto& Model = Creature == C::OrcSiegeLizard ? Lizard : Creature == C::FireDragon ? Fire : Ice;
            TestEqual(TEXT("Detailed creatures request a runtime distance LOD"), Model.bGenerateSimplifiedLod, !bProxy);
            const auto* Anchor = Model.Parts.FindByPredicate([](const auto& Piece) { return Piece.Feature == F::LaunchPoint; });
            if (TestNotNull(TEXT("Each model has an attack origin"), Anchor))
                TestTrue(TEXT("Effects start at the visible launch socket"), Anchor->Transform.GetTranslation().Equals(RegimentFantasyCreatureMuzzle(Creature)));
        }
    }
    using Part = ERegimentCreaturePart;
    for (const auto Creature : {C::FireDragon, C::IceDragon, C::OrcSiegeLizard})
    {
        const auto Live = BuildRegimentFantasyCreature(Creature);
        const auto Fallen = BuildRegimentFallenCreature(Creature);
        int32 Count = 0;
        for (int32 I = 0; I < int32(Part::Count); ++I)
            Count += RegimentCreatureSection(Creature, Part(I)).Parts.Num();
        TestEqual(TEXT("Animation sections retain every piece exactly once"), Count, Live.Parts.Num());
        TestEqual(TEXT("Fallen silhouette retains wings, limbs and equipment"), Fallen.Parts.Num(), Count);
        TestTrue(TEXT("Fallen silhouette differs from standing"), !Fallen.Bounds.GetExtent().Equals(Live.Bounds.GetExtent(), 2.));
        FRegimentCreatureMotion Motion;
        Motion.ShotAge = 0.;
        TestTrue(TEXT("Launch frame matches loaded socket"), RegimentCreatureLaunchAt(Creature, Motion).Equals(RegimentFantasyCreatureMuzzle(Creature)));
        Motion.ShotAge = .32;
        TestTrue(TEXT("Socket follows the animated jaw or tail"), FVector::Dist(RegimentCreatureLaunchAt(Creature, Motion),
            RegimentFantasyCreatureMuzzle(Creature)) > 8.);
    }
    const auto Fore = RegimentCreatureSection(C::OrcSiegeLizard, Part::LeftForeleg);
    const auto Hind = RegimentCreatureSection(C::OrcSiegeLizard, Part::LeftHindleg);
    TestTrue(TEXT("The lizard balances on its hind feet"), Fore.Bounds.Min.Z > 60. && Hind.Bounds.Min.Z < 8.);
    FRegimentCreatureMotion Ground;
    Ground.Phase = .9;
    Ground.Walk = 1.;
    auto Flying = Ground;
    Flying.Flight = 1.;
    Flying.Walk = 0.;
    const auto Wing = RegimentCreaturePartPose(C::FireDragon, Part::RightWing, Ground);
    const auto AirWing = RegimentCreaturePartPose(C::FireDragon, Part::RightWing, Flying);
    TestFalse(TEXT("Takeoff opens the wings"), Wing.Equals(AirWing));
    Flying.Phase += 1.6;
    TestFalse(TEXT("Airborne wings beat"), AirWing.Equals(RegimentCreaturePartPose(C::FireDragon, Part::RightWing, Flying)));
    Flying.StrikePhase = .5;
    TestFalse(TEXT("A melee strike drives the head"), RegimentCreaturePartPose(C::FireDragon, Part::Head, Flying).Equals(FTransform::Identity));
    return true;
}
#endif

