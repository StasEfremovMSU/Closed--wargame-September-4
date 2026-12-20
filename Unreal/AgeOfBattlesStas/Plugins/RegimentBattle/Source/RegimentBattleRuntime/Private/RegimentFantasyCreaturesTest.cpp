#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentBattlePlayback.h"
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
        TestTrue(TEXT("The ice dragon carries its own crown and ice growths"), Ice.Parts.Num() > Fire.Parts.Num());
        for (const auto* Dragon : {&Fire, &Ice})
        {
            int32 Wings = 0;
            for (const auto& Piece : Dragon->Parts)
                Wings += Piece.Primitive == P::BatMembrane;
            TestEqual(TEXT("Two scalloped membranes span each dragon"), Wings, 2);
        }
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
    const auto LizardHead = RegimentCreatureSection(C::OrcSiegeLizard, Part::Head);
    const auto LizardJaw = RegimentCreatureSection(C::OrcSiegeLizard, Part::Jaw);
    TestTrue(TEXT("A siege lizard has separate articulated skull and lower jaw sections"),
        LizardHead.Parts.Num() > 8 && LizardJaw.Parts.Num() >= 5);
    FRegimentCreatureMotion LizardStrike;
    LizardStrike.StrikePhase = .36;
    TestTrue(TEXT("The siege lizard opens its lower jaw independently before a bite"),
        !RegimentCreaturePartPose(C::OrcSiegeLizard, Part::Head, LizardStrike).GetRotation().Equals(
            RegimentCreaturePartPose(C::OrcSiegeLizard, Part::Jaw, LizardStrike).GetRotation(), .05));
    const auto IceWingRoot = RegimentCreaturePartPose(C::IceDragon, Part::RightWing, {.Phase = 2., .Flight = 1.});
    const auto IceWingTip = RegimentCreaturePartPose(C::IceDragon, Part::RightWingTip, {.Phase = 2., .Flight = 1.});
    TestTrue(TEXT("The ice dragon's continuous membrane follows its shoulder without splitting"), IceWingRoot.Equals(IceWingTip));
    auto IceCruise = FRegimentCreatureMotion{.Phase = 1., .Flight = 1., .HighFlight = 1.};
    const auto Gliding = RegimentCreaturePartPose(C::IceDragon, Part::RightWing, IceCruise);
    IceCruise.HighFlight = 0.;
    TestFalse(TEXT("High-altitude flight gives the ice dragon a distinct glide"),
        Gliding.Equals(RegimentCreaturePartPose(C::IceDragon, Part::RightWing, IceCruise), .01));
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentIceDragonGroundContactTest, "RegimentBattle.Presentation.IceDragonGroundContact",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentIceDragonGroundContactTest::RunTest(const FString&)
{
    constexpr auto Frost = ERegimentFantasyCreature::IceDragon;
    using Part = ERegimentCreaturePart;
    const auto CheckFoot = [&](Part Section, FVector Heel, FVector Toe)
    {
        double GroundClearance = 0.;
        double SwingClearance = 0.;
        for (int32 Sample = 0; Sample < 32; ++Sample)
        {
            FRegimentCreatureMotion Motion{.Phase = Sample * (2. * UE_DOUBLE_PI / 32.), .Walk = 1.};
            const auto Ground = RegimentCreaturePartPose(Frost, Section, Motion);
            const double Height = FMath::Min(Ground.TransformPosition(Heel).Z, Ground.TransformPosition(Toe).Z);
            GroundClearance = FMath::Min(GroundClearance, Height);
            SwingClearance = FMath::Max(SwingClearance, Height);
            Motion.Flight = .001;
            const auto Transition = RegimentCreaturePartPose(Frost, Section, Motion);
            TestTrue(TEXT("A claw blends continuously out of the grounded pose when taking off"),
                FVector::Dist(Ground.TransformPosition(Toe), Transition.TransformPosition(Toe)) < 2.);
        }
        TestTrue(FString::Printf(TEXT("Authored claw %d clears the ground throughout a stride (lowest %.1f cm)"),
            int32(Section), GroundClearance), GroundClearance > -1.);
        TestTrue(TEXT("The moving claw lifts visibly during its return swing"), SwingClearance > 6.);
    };
    CheckFoot(Part::RightForeleg, FVector(132, 92, 0), FVector(240.2, 110, 0));
    CheckFoot(Part::LeftForeleg, FVector(132, -92, 0), FVector(240.2, -110, 0));
    CheckFoot(Part::RightHindleg, FVector(-165, 94, 0), FVector(-55, 111, 0));
    CheckFoot(Part::LeftHindleg, FVector(-165, -94, 0), FVector(-55, -111, 0));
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
            Motion.StrikePhase = .35;
            const auto Gap = [&]
            {
                const auto Head = RegimentCreaturePartPose(Dragon, Part::Head, Motion);
                const auto Jaw = RegimentCreaturePartPose(Dragon, Part::Jaw, Motion);
                return Head.GetRotation().AngularDistance(Jaw.GetRotation());
            };
            const double OpenJaw = Gap();
            Motion.StrikePhase = .50;
            const auto Contact = RegimentCreatureLaunchAt(Dragon, Motion);
            const double ClosedJaw = Gap();
            Motion.StrikePhase = .73;
            const auto FollowThrough = RegimentCreatureLaunchAt(Dragon, Motion);
            TestTrue(TEXT("A bite pulls back before making contact"), Anticipation.X < Rest.X - 12.);
            TestTrue(TEXT("The bite carries forward into contact"), Contact.X > Rest.X + 70.);
            TestTrue(TEXT("The jaw snaps shut at contact"), OpenJaw > ClosedJaw + .35);
            TestTrue(TEXT("The head sweeps sideways after the bite"), FMath::Abs(FollowThrough.Y - Rest.Y) > 24.);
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
            const TCHAR* Species = Dragon == C::FireDragon ? TEXT("Cinder") : TEXT("Ice dragon");
            TestTrue(FString::Printf(TEXT("%s reaches forward at breath release (flight %.0f, %.1f cm)"),
                Species, Flight, Release.X - Rest.X), Release.X > Rest.X + 10.);
            TestTrue(TEXT("The jaw opens independently at breath release"), !Jaw.GetRotation().Equals(Head.GetRotation(), .05));
            if (TestNotNull(TEXT("The mouth contains the visible launch socket"), Socket))
                TestTrue(TEXT("The moving breath origin is attached to the visible launch socket"),
                    Release.Equals(Jaw.TransformPosition(Socket->Transform.GetTranslation()), .1));
            Motion.ShotAge = .32;
            TestTrue(TEXT("Breath has visible follow-through"), FVector::Dist(Release, RegimentCreatureLaunchAt(Dragon, Motion)) > 8.);
            Motion.ShotAge = .56;
            TestTrue(TEXT("The mouth remains distinctly open through the stream"),
                RegimentCreaturePartPose(Dragon, Part::Jaw, Motion).GetRotation().AngularDistance(
                    RegimentCreaturePartPose(Dragon, Part::Head, Motion).GetRotation()) > FMath::DegreesToRadians(20.));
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
    for (const C Species : {C::FireDragon, C::IceDragon})
    {
        Motion.HighFlight = 1.;
        double Min = 10000.;
        double Max = -10000.;
        for (int32 Sample = 0; Sample <= 24; ++Sample)
        {
            Motion.Phase = Sample * .23;
            const auto Body = RegimentCreaturePartPose(Species, Part::Body, Motion);
            const auto Wing = RegimentCreaturePartPose(Species, Part::RightWingTip, Motion);
            const double Height = Body.InverseTransformPosition(Wing.TransformPosition(RightTip)).Z;
            Min = FMath::Min(Min, Height);
            Max = FMath::Max(Max, Height);
        }
        TestTrue(FString::Printf(TEXT("%s high hover wingbeat spans %.1f cm within about one second"),
            Species == C::FireDragon ? TEXT("Fire dragon") : TEXT("Ice dragon"), Max - Min), Max - Min > 200.);
    }
    Motion.HighFlight = 0.;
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
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDragonHitRigTest, "RegimentBattle.Presentation.DragonHitRig",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDragonHitRigTest::RunTest(const FString&)
{
    using Creature = ERegimentFantasyCreature;
    using Part = ERegimentCreaturePart;
    for (const auto Species : {Creature::FireDragon, Creature::IceDragon})
    {
        FRegimentCreatureMotion Ground{.Phase = 1.5, .Walk = .5};
        const auto PartPose = [&](Part Section, const FRegimentCreatureMotion& Motion)
        {
            return RegimentCreaturePartPose(Species, Section, Motion);
        };
        auto Hit = Ground;
        Hit.HitRecoil = FVector(-.65, .65, 0.);
        const bool bFire = Species == Creature::FireDragon;
        for (const double Side : {-1., 1.})
        {
            const auto Foreleg = Side < 0. ? Part::LeftForeleg : Part::RightForeleg;
            const FVector Claw = bFire ? FVector(138, Side * 92, 16) : FVector(186, Side * 94, 0);
            const FVector Hip(108, Side * 52, 236);
            const FVector HipInBody = PartPose(Part::Body, Ground).InverseTransformPosition(
                PartPose(Foreleg, Ground).TransformPosition(Hip));
            TestTrue(TEXT("A reacting dragon keeps its grounded claw on the authored stride path"),
                PartPose(Foreleg, Hit).TransformPosition(Claw).Equals(PartPose(Foreleg, Ground).TransformPosition(Claw), .1));
            TestTrue(TEXT("The reacting shoulder stays attached to the leg at the hip"),
                PartPose(Foreleg, Hit).TransformPosition(Hip).Equals(PartPose(Part::Body, Hit).TransformPosition(HipInBody), .1));
            Hit.Climb = -1.;
            Hit.Flight = .3399;
            const auto Braced = PartPose(Foreleg, Hit);
            Hit.Flight = .3401;
            const auto Airborne = PartPose(Foreleg, Hit);
            TestTrue(TEXT("The landing claw rotates continuously under recoil"),
                FMath::RadiansToDegrees(Braced.GetRotation().AngularDistance(Airborne.GetRotation())) < .15);
            Hit.Climb = Hit.Flight = 0.;
        }
        Hit.ShotAge = .32;
        const auto Jaw = PartPose(Part::Jaw, Hit);
        TestTrue(TEXT("A damage reaction leaves an outgoing breath attached to the posed jaw"),
            RegimentCreatureLaunchAt(Species, Hit).Equals(Jaw.TransformPosition(RegimentFantasyCreatureMuzzle(Species)), .01));
        TestTrue(TEXT("A dragon can still open its mouth while releasing breath during a hit"),
            FMath::RadiansToDegrees(Jaw.GetRotation().AngularDistance(PartPose(Part::Head, Hit).GetRotation())) > 20.);
        Hit.ShotAge = -1.;
        const FVector BeforeStrike = RegimentCreatureLaunchAt(Species, Hit);
        Hit.StrikePhase = .5;
        TestTrue(TEXT("A dragon can still lunge while reacting to damage"),
            RegimentCreatureLaunchAt(Species, Hit).X > BeforeStrike.X + 10.);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDragonMotionTimingTest, "RegimentBattle.Presentation.DragonMotionTiming",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDragonMotionTimingTest::RunTest(const FString&)
{
    using Creature = ERegimentFantasyCreature;
    using Part = ERegimentCreaturePart;
    for (const auto Species : {Creature::FireDragon, Creature::IceDragon})
    {
        const auto PartPose = [&](Part Section, const FRegimentCreatureMotion& Motion)
        {
            return RegimentCreaturePartPose(Species, Section, Motion);
        };
        const auto IdleHead = PartPose(Part::Head, {});
        bool bHeadMoves = false;
        bool bKeepsScale = true;
        int32 Strokes = 0;
        double PreviousRoll = 0.;
        bool bRising = false;
        for (int32 Frame = 0; Frame <= 165; ++Frame)
        {
            const double Phase = FRegimentBattlePlayback::BattleSeconds(Frame / 60.) * 5.2;
            const FRegimentCreatureMotion Ground{.Phase = Phase};
            for (const auto Section : {Part::Body, Part::Neck, Part::Head, Part::Jaw, Part::RightWing, Part::TailTip})
                bKeepsScale &= PartPose(Section, Ground).GetScale3D().Equals(FVector::OneVector, .001);
            bHeadMoves |= !PartPose(Part::Head, Ground).Equals(IdleHead, .01);

            const FRegimentCreatureMotion Air{.Phase = Phase, .Flight = 1.};
            const double Roll = PartPose(Part::RightWing, Air)
                .GetRelativeTransform(PartPose(Part::Body, Air)).Rotator().Roll;
            if (Frame > 0)
            {
                Strokes += bRising && Roll < PreviousRoll;
                bRising = Roll > PreviousRoll;
            }
            PreviousRoll = Roll;
        }
        TestTrue(TEXT("The grounded dragon retains model scale through its breathing cycle"), bKeepsScale);
        TestTrue(TEXT("The grounded dragon still breathes through head and neck motion"), bHeadMoves);
        TestEqual(TEXT("Normal playback shows three wing strokes starting in 2.75 seconds"), Strokes, 3);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCinderCrownAuthoredPoseTest, "RegimentBattle.Presentation.CinderCrownAuthoredPose",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCinderCrownAuthoredPoseTest::RunTest(const FString& Parameters)
{
    constexpr auto Cinder = ERegimentFantasyCreature::FireDragon;
    using Part = ERegimentCreaturePart;

    // Points from the sculpt's upper wing fingers, membrane seam and foreclaw.
    const FVector RightFinger(-240., 469., 532.);
    const FVector Seam(10., 240., 628.);
    const FVector Claw(138., 82., 16.);
    FRegimentCreatureMotion Motion;
    const auto Ground = RegimentCreaturePartPose(Cinder, Part::RightWingTip, Motion);
    const auto Stand = RegimentCreaturePartPose(Cinder, Part::RightForeleg, Motion);
    const auto Muzzle = RegimentCreatureLaunchAt(Cinder, Motion);
    TestTrue(TEXT("The launch origin meets the opening between Cinder's jaws"),
        Muzzle.X > 428. && Muzzle.X < 438. && Muzzle.Z > 456. && Muzzle.Z < 470.);

    Motion.Phase = 5.2;
    const auto IdleWing = RegimentCreaturePartPose(Cinder, Part::RightWingTip, Motion);
    const auto IdleHead = RegimentCreaturePartPose(Cinder, Part::Head, Motion);
    const auto IdleTail = RegimentCreaturePartPose(Cinder, Part::TailTip, Motion);
    TestTrue(TEXT("The idle clip shifts the wings, head and tail"),
        !Ground.Equals(IdleWing) && !IdleHead.Equals(FTransform::Identity) && !IdleTail.Equals(FTransform::Identity));
    Motion.Walk = 1.;
    const auto Walk = RegimentCreaturePartPose(Cinder, Part::RightForeleg, Motion);
    TestTrue(TEXT("The front foot takes a step without digging into the floor"),
        FMath::Abs(Walk.TransformPosition(Claw).X - Stand.TransformPosition(Claw).X) > 25. &&
            Walk.TransformPosition(Claw).Z >= Stand.TransformPosition(Claw).Z - 3.);

    Motion.Phase = 0.;
    Motion.Walk = 0.;
    Motion.Flight = 1.;
    const auto Cruise = RegimentCreaturePartPose(Cinder, Part::RightWingTip, Motion);
    TestTrue(TEXT("Flight lowers Cinder's raised rest wing and opens its span"),
        Cruise.TransformPosition(RightFinger).Y > Ground.TransformPosition(RightFinger).Y + 25. &&
            Cruise.TransformPosition(RightFinger).Z < Ground.TransformPosition(RightFinger).Z - 160.);

    double LowMin = 10000.;
    double LowMax = -10000.;
    double HighMin = 10000.;
    double HighMax = -10000.;
    for (int32 Sample = 0; Sample <= 24; ++Sample)
    {
        Motion.Phase = Sample * (42. / 24. * 5.2 / 24.);
        Motion.HighFlight = 0.;
        const auto LowRoot = RegimentCreaturePartPose(Cinder, Part::RightWing, Motion);
        const auto LowTip = RegimentCreaturePartPose(Cinder, Part::RightWingTip, Motion);
        TestTrue(TEXT("Both edges of Cinder's continuous membrane move together"),
            LowRoot.Equals(LowTip, .001) && LowRoot.TransformPosition(Seam).Equals(LowTip.TransformPosition(Seam), .1));
        const double LowHeight = LowTip.TransformPosition(RightFinger).Z;
        LowMin = FMath::Min(LowMin, LowHeight);
        LowMax = FMath::Max(LowMax, LowHeight);

        Motion.HighFlight = 1.;
        const auto HighTip = RegimentCreaturePartPose(Cinder, Part::RightWingTip, Motion);
        const double HighHeight = HighTip.TransformPosition(RightFinger).Z;
        HighMin = FMath::Min(HighMin, HighHeight);
        HighMax = FMath::Max(HighMax, HighHeight);
    }
    TestTrue(TEXT("High cruise carries a longer glide while low cruise uses a full wingbeat"),
        HighMax - HighMin + 45. < LowMax - LowMin);

    Motion.Phase = 0.;
    Motion.Flight = .42;
    Motion.HighFlight = 0.;
    Motion.Climb = 1.;
    const auto Takeoff = RegimentCreaturePartPose(Cinder, Part::Body, Motion).Rotator();
    Motion.Climb = -1.;
    const auto Landing = RegimentCreaturePartPose(Cinder, Part::Body, Motion).Rotator();
    TestTrue(TEXT("A low takeoff lifts the chest and a landing pitches it forward"),
        Takeoff.Pitch > 5. && Landing.Pitch < -4.);
    return true;
}
#endif
