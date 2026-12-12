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
        if (Creature == C::OrcSiegeLizard)
        {
            const auto Release = RegimentCreatureLaunchAt(Creature, Motion);
            Motion.ShotAge = -.20;
            const auto Cocking = RegimentCreatureLaunchAt(Creature, Motion);
            Motion.ShotAge = .20;
            const auto Recovering = RegimentCreatureLaunchAt(Creature, Motion);
            TestTrue(TEXT("The stone leaves at the highest point of the tail swing"),
                Release.Z > Cocking.Z && Release.Z > Recovering.Z);
        }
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDragonAttackPoseTest, "RegimentBattle.Presentation.DragonAttackPose",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDragonAttackPoseTest::RunTest(const FString& Parameters)
{
    using C = ERegimentFantasyCreature;
    using Part = ERegimentCreaturePart;
    for (const auto Dragon : {C::FireDragon, C::IceDragon})
    {
        const auto JawGeometry = RegimentCreatureSection(Dragon, Part::Jaw);
        const auto* Socket = JawGeometry.Parts.FindByPredicate([](const auto& Piece)
            { return Piece.Feature == ERegimentAncientFeature::LaunchPoint; });
        for (const double Flight : {0., 1.})
        {
            FRegimentCreatureMotion Motion;
            Motion.Flight = Flight;
            const auto Rest = RegimentCreatureLaunchAt(Dragon, Motion);
            Motion.StrikePhase = .20;
            const auto Anticipation = RegimentCreatureLaunchAt(Dragon, Motion);
            Motion.StrikePhase = .50;
            const auto Contact = RegimentCreatureLaunchAt(Dragon, Motion);
            Motion.StrikePhase = .73;
            const auto FollowThrough = RegimentCreatureLaunchAt(Dragon, Motion);
            TestTrue(TEXT("A bite pulls back before making contact"), Anticipation.X < Rest.X - 12.);
            TestTrue(TEXT("The bite carries forward into contact"), Contact.X > Rest.X + 20.);
            TestTrue(TEXT("The bite retracts after contact"), FollowThrough.X < Contact.X - 15.);

            Motion.StrikePhase = 0.;
            Motion.ShotAge = 0.;
            const auto Launch = RegimentCreatureLaunchAt(Dragon, Motion);
            TestTrue(TEXT("The breath starts at the pre-launch mouth position"), Launch.Equals(Rest, .1));
            Motion.ShotAge = .001;
            TestTrue(TEXT("Jaw and muzzle open continuously through the launch frame"),
                FVector::Dist(Launch, RegimentCreatureLaunchAt(Dragon, Motion)) < 1.);
            Motion.ShotAge = .12;
            const auto Release = RegimentCreatureLaunchAt(Dragon, Motion);
            const auto Jaw = RegimentCreaturePartPose(Dragon, Part::Jaw, Motion);
            const auto Head = RegimentCreaturePartPose(Dragon, Part::Head, Motion);
            TestTrue(TEXT("Breath extends from the rest pose at release"), Release.X > Rest.X + 10.);
            TestTrue(TEXT("The jaw opens independently at breath release"), !Jaw.GetRotation().Equals(Head.GetRotation(), .05));
            if (TestNotNull(TEXT("The mouth contains the visible launch socket"), Socket))
                TestTrue(TEXT("The moving breath origin is attached to the visible launch socket"),
                    Release.Equals(Jaw.TransformPosition(Socket->Transform.GetTranslation()), .1));
            Motion.ShotAge = .32;
            TestTrue(TEXT("Breath has visible follow-through"), FVector::Dist(Release, RegimentCreatureLaunchAt(Dragon, Motion)) > 8.);
            Motion.ShotAge = 1.2;
            TestTrue(TEXT("The mouth settles after breath release"), Rest.Equals(RegimentCreatureLaunchAt(Dragon, Motion), .1));
            Motion.SpellWindup = .57;
            TestTrue(TEXT("A spell gathers from the raised muzzle"), RegimentCreatureLaunchAt(Dragon, Motion).Z > Rest.Z + 16.);
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDragonFlightPoseTest, "RegimentBattle.Presentation.DragonFlightPose",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDragonFlightPoseTest::RunTest(const FString& Parameters)
{
    using C = ERegimentFantasyCreature;
    using Part = ERegimentCreaturePart;
    const FVector RightTip(0, 620, 340);
    auto LeftTip = RightTip;
    LeftTip.Y *= -1.;
    double LargestWingHeightDifference = 0.;
    double GreatestBodyBank = 0.;
    FRegimentCreatureMotion Motion;
    Motion.Flight = 1.;
    for (int32 Sample = 0; Sample < 32; ++Sample)
    {
        Motion.Phase = Sample * .4;
        const FTransform Right = RegimentCreaturePartPose(C::FireDragon, Part::RightWingTip, Motion);
        const FTransform Left = RegimentCreaturePartPose(C::FireDragon, Part::LeftWingTip, Motion);
        const double HeightDifference = FMath::Abs(Right.TransformPosition(RightTip).Z - Left.TransformPosition(LeftTip).Z);
        LargestWingHeightDifference = FMath::Max(LargestWingHeightDifference, HeightDifference);
        const auto Body = RegimentCreaturePartPose(C::FireDragon, Part::Body, Motion);
        GreatestBodyBank = FMath::Max(GreatestBodyBank, FMath::Abs(Body.Rotator().Roll));
        for (int32 Index = 0; Index < int32(Part::Count); ++Index)
            TestFalse(TEXT("Every part has a finite transform throughout flight"),
                RegimentCreaturePartPose(C::FireDragon, Part(Index), Motion).ContainsNaN());
        const FTransform RightWing = RegimentCreaturePartPose(C::FireDragon, Part::RightWing, Motion);
        const FVector Elbow(10, 126, 308);
        TestTrue(TEXT("The articulated membrane stays attached at the elbow"),
            Right.TransformPosition(Elbow).Equals(RightWing.TransformPosition(Elbow), .1));
    }
    TestTrue(TEXT("Opposing wings differ in height as the dragon banks"), LargestWingHeightDifference > 55.);
    TestTrue(TEXT("The torso leans into the airborne bank"), GreatestBodyBank > 5.);
    Motion.Flight = .5;
    Motion.Climb = 1.;
    const FVector Claw(138, 92, 16);
    const FVector Tucked = RegimentCreaturePartPose(C::FireDragon, Part::RightForeleg, Motion).TransformPosition(Claw);
    Motion.Climb = -1.;
    const FVector Extended = RegimentCreaturePartPose(C::FireDragon, Part::RightForeleg, Motion).TransformPosition(Claw);
    TestTrue(TEXT("The dragon reaches forward to land after tucking its legs to climb"), Extended.X > Tucked.X + 65.);
    FRegimentCreatureMotion Ground = Motion;
    Ground.Flight = 0.;
    Motion.Flight = .001;
    TestTrue(TEXT("The landing pose blends into the grounded pose"),
        FVector::Dist(RegimentCreaturePartPose(C::FireDragon, Part::RightForeleg, Motion).TransformPosition(Claw),
            RegimentCreaturePartPose(C::FireDragon, Part::RightForeleg, Ground).TransformPosition(Claw)) < 3.);
    return true;
}
#endif
