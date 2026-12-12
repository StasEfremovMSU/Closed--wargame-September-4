#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentMagicEffects.h"
#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"
#include "Materials/MaterialInterface.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Magic.h"
THIRD_PARTY_INCLUDES_END

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSpellGlowMaterialTest, "RegimentBattle.Effects.SpellGlowMaterial",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSpellGlowMaterialTest::RunTest(const FString&)
{
    const auto* Material = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/Battle/Materials/M_RegimentSpellGlow.M_RegimentSpellGlow"));
    if (!TestNotNull(TEXT("The project spell glow material loads"), Material))
        return false;
    FLinearColor Color = FLinearColor::Black;
    return TestTrue(TEXT("The spell glow exposes a Color vector parameter"),
        Material->GetVectorParameterValue(FMaterialParameterInfo(FName(TEXT("Color"))), Color));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPersistentSpellEffectsTest, "RegimentBattle.Effects.PersistentSpellGeometry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPersistentSpellEffectsTest::RunTest(const FString&)
{
    using namespace RegimentMagicEffects;
    using battle::SpellKind;
    const FVector Feet(100., 200., 300.);
    const FTransform Anchor(FQuat(FVector::UpVector, UE_PI / 2.), Feet);
    TArray<FTransform> Warm, Granite, Grass, GrassLater, Poison, Net, NetLater, Wind, WindLater, Rocks;
    AppendPersistent(Warm, SpellKind::BookWaterLightImmunity, Anchor, 100., 0);
    AppendPersistent(Granite, SpellKind::BookAurochsGraniteArmor, Anchor, 100., 0);
    AppendPersistent(Grass, SpellKind::NatureSnare, Anchor, 100., 0);
    AppendPersistent(GrassLater, SpellKind::NatureSnare, Anchor, 103.5, 0);
    TestTrue(TEXT("Light Immunity surrounds the target with a warm glow"), Warm.Num() == 1 &&
        FVector::Dist(Warm[0].GetLocation(), Feet) < 70. &&
        BatchColor(PersistentBatchIndex(SpellKind::BookWaterLightImmunity)).R > .8f);
    TestTrue(TEXT("Granite Armor adds one glow close to an affected soldier's body"), Granite.Num() == 1 &&
        Granite[0].GetLocation().Z > Feet.Z + 50. && Granite[0].GetLocation().Z < Feet.Z + 170.);
    TestTrue(TEXT("Living Grass grows and sways near the soldier's feet"), Grass.Num() == 3 && GrassLater.Num() == 3 &&
        Grass[0].GetLocation().Z > Feet.Z && Grass[0].GetLocation().Z < Feet.Z + 65. && !Grass[0].Equals(GrassLater[0]));

    const FTransform Blade(FQuat(FVector::ForwardVector, .5), Feet + FVector(16., 40., 110.), FVector(.12, .12, .5));
    AppendPersistent(Poison, SpellKind::BookGravePoisonWeapon, Blade, 100., 0);
    TestTrue(TEXT("Poison Glow follows the visible blade pose in one instance"), Poison.Num() == 1 &&
        Poison[0].GetLocation().Equals(Blade.GetLocation()) && Poison[0].GetRotation().Equals(Blade.GetRotation()));

    AppendPersistent(Net, SpellKind::BookGraveMagicNet, Anchor, 100., 0);
    AppendPersistent(NetLater, SpellKind::BookGraveMagicNet, Anchor, 104., 0);
    TestTrue(TEXT("The mesh of the Magic Net rises above the affected soldiers"), Net.Num() >= 12 &&
        NetLater.Num() == Net.Num() && Net.Last().GetLocation().Z > Feet.Z + 150.);
    TestTrue(TEXT("The net moves as it rises"), Net.Num() && NetLater.Num() &&
        !FMath::IsNearlyEqual(Net.Last().GetLocation().Z, NetLater.Last().GetLocation().Z));

    AppendPersistent(Wind, SpellKind::BookAirStrongWind, Anchor, 100., 0);
    AppendPersistent(WindLater, SpellKind::BookAirStrongWind, Anchor, 102., 0);
    TestTrue(TEXT("Strong Wind carries streaks along the cast direction above the target"), Wind.Num() >= 8 &&
        WindLater.Num() == Wind.Num() && Wind[0].GetLocation().Z > Feet.Z + 200. &&
        FMath::Abs(Wind[0].GetLocation().Y - WindLater[0].GetLocation().Y) > 15.);

    AppendStoneWall(Rocks, Feet, battle::SpellCircle::Power, 0, 0,
        [&](const FVector& Point) { return Point.Z + (Point.X - Feet.X) * .1; });
    TestTrue(TEXT("The rocks span the full Power wall width and follow its slope"), Rocks.Num() >= 12 &&
        Rocks[0].GetLocation().X < Feet.X - 850. && Rocks.Last().GetLocation().X > Feet.X + 850. &&
        Rocks.Last().GetLocation().Z > Rocks[0].GetLocation().Z + 100.);
    TestTrue(TEXT("Neighboring rocks show irregular silhouettes"), Rocks.Num() >= 2 &&
        !Rocks[0].GetRotation().Equals(Rocks[1].GetRotation()) && !Rocks[0].GetScale3D().Equals(Rocks[1].GetScale3D()));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSpellAnimationTimingTest, "RegimentBattle.Effects.SpellAnimationTiming",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSpellAnimationTimingTest::RunTest(const FString&)
{
    using namespace RegimentMagicEffects;
    using battle::SpellKind;
    TestEqual(TEXT("Fire bolt flare lasts 50 percent longer"), PulseDuration(SpellKind::FireBolt), 9.);
    TestEqual(TEXT("Tornado lasts 50 percent longer"), PulseDuration(SpellKind::BookAirTornado), 48.);
    TestEqual(TEXT("Fire pillar lasts 50 percent longer"), PulseDuration(SpellKind::BookFirePillar), 36.);
    TestEqual(TEXT("Raising a skeleton lasts 50 percent longer"), PulseDuration(SpellKind::GraveRaise), 19.5);
    TestEqual(TEXT("Wall debris lasts 50 percent longer"), WallDispersalTicks, 42.);
    TestTrue(TEXT("Gesture is two thirds complete when the simulation resolves the spell"),
        FMath::IsNearlyEqual(WindupPhase(0.), 2. / 3.));
    TestEqual(TEXT("Gesture completes ten ticks after simulation resolution"), WindupPhase(10.), 1.);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentWingedDemonTest, "RegimentBattle.Effects.WingedDemonDive",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentWingedDemonTest::RunTest(const FString&)
{
    using namespace RegimentMagicEffects;
    TestTrue(TEXT("The dive lasts at least three seconds at twenty ticks per second"), PulseDuration(battle::SpellKind::BookGraveWingedDemon) >= 60.);
    TestTrue(TEXT("Illusion magic has a golden hue"), BatchColor(6).G > BatchColor(6).B * 3);
    const FVector Hand(0, 0, 140), Victim(1200, 0, 20);
    const auto Sample = [&](double T, FVector& Body, FVector& LeftTip, FVector& RightTip)
    {
        TArray<FTransform> Bodies, Left, Right, Smoke;
        AppendWingedDemon(Bodies, Left, Right, Smoke, Hand, Victim, T, false);
        if (Bodies.Num() != 1 || Left.Num() != 1 || Right.Num() != 1)
            return false;
        Body = Bodies[0].GetLocation();
        LeftTip = Left[0].TransformPosition(FVector(0, -135, 0));
        RightTip = Right[0].TransformPosition(FVector(0, 135, 0));
        return true;
    };
    FVector Launch, L1, R1, L2;
    FVector High = FVector::ZeroVector;
    FVector Dive = FVector::ZeroVector;
    FVector R2 = FVector::ZeroVector;
    if (TestTrue(TEXT("Body and both wings are present during launch, flight and dive"),
        Sample(0., Launch, L1, R1) && Sample(.35, High, L1, R1) && Sample(.79, Dive, L2, R2)))
    {
        TestTrue(TEXT("Demon emerges from a nearby overhead portal and dives onto the victim"), FVector::Dist2D(Launch, Victim) <= 300. && Launch.Z > Victim.Z + 320. &&
            High.Z > Hand.Z + 120. && FVector::Dist(Dive, Victim + FVector(0, 0, 90)) < 45.);
        TestTrue(TEXT("Wings span the body and beat together"), L1.Y < High.Y - 80. && R1.Y > High.Y + 80. &&
            FMath::Abs((R1.Z - High.Z) - (R2.Z - Dive.Z)) > 12.);
    }
    TArray<FTransform> Bodies, Left, Right, Smoke;
    AppendWingedDemon(Bodies, Left, Right, Smoke, Hand, Victim, .9, true);
    TestTrue(TEXT("After contact the demon pulls up and away while smoke stays on the struck unit"),
        Bodies.Num() == 1 && Left.Num() == 1 && Right.Num() == 1 &&
        Bodies[0].GetLocation().X > Victim.X + 28. && Bodies[0].GetLocation().Z > Victim.Z + 120. &&
        Smoke.Num() == 5 && FVector::Dist2D(Smoke[0].GetLocation(), Victim) < 80.);
    Bodies.Reset();
    Left.Reset();
    Right.Reset();
    Smoke.Reset();
    AppendWingedDemon(Bodies, Left, Right, Smoke, Hand, Victim, 1., true);
    TestTrue(TEXT("Effect ends"), Bodies.IsEmpty() && Left.IsEmpty() && Right.IsEmpty() && Smoke.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentCinematicSpellCoverageTest, "RegimentBattle.Effects.CinematicSpellCoverage",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentCinematicSpellCoverageTest::RunTest(const FString&)
{
    using namespace RegimentMagicEffects;
    using battle::SpellKind;
    const FVector Hand(0., 0., 140.), Victim(1200., 0., 20.);
    for (int32 I = 0; I < int32(SpellKind::Count); ++I)
    {
        const auto Spell = static_cast<SpellKind>(I);
        const FString Name = FString::Printf(TEXT("Spell %d"), I);
        const int32 Palette = DetailBatchIndex(Spell);
        TestTrue(Name + TEXT(" has a detail palette"), Palette >= FirstDetailBatch && Palette < FirstPersistentBatch);
        TArray<FTransform> Charge, Flight, Impact, Self, Failure, Ended;
        AppendDetailWindup(Charge, Spell, Hand, Victim, .26);
        AppendDetailWindup(Flight, Spell, Hand, Victim, .86);
        const double ImpactTime = Spell == SpellKind::BookGraveWingedDemon ? DemonContact : .30;
        AppendDetailPulse(Impact, Spell, Hand, Victim, ImpactTime, true);
        AppendDetailPulse(Self, Spell, Victim, Victim, ImpactTime, true);
        AppendDetailPulse(Failure, Spell, Hand, Victim, ImpactTime, false);
        AppendDetailPulse(Ended, Spell, Hand, Victim, 1., true);
        const auto Check = [&](const TArray<FTransform>& Instances, const TCHAR* Phase)
        {
            TestTrue(Name + Phase, Instances.Num() >= 1 && Instances.Num() <= 24 &&
                Algo::AllOf(Instances, [](const FTransform& Part)
                { return Part.IsValid() && Part.GetScale3D().GetMin() > 0.; }));
        };
        Check(Charge, TEXT(" draws a finite bounded gather"));
        Check(Flight, TEXT(" draws a finite bounded release"));
        Check(Impact, TEXT(" draws a finite bounded hit"));
        Check(Self, TEXT(" draws a finite bounded self-cast"));
        TestTrue(Name + TEXT(" gathers around the posed hand"), Algo::AllOf(Charge, [&](const FTransform& Part)
            { return FVector::Dist(Part.GetLocation(), Hand) < 85.; }));
        TestTrue(Name + TEXT(" uses a restrained resistance mark"),
            Failure.Num() >= 1 && Failure.Num() <= 3 && Failure.Num() < Impact.Num());
        TestTrue(Name + TEXT(" expires"), Ended.IsEmpty());
    }

    TArray<FTransform> Rake, Miss, Pillar, Braided, Repeat, Saturated;
    AppendDetailPulse(Rake, SpellKind::BookGraveWingedDemon, Hand, Victim, DemonContact, true);
    AppendDetailPulse(Miss, SpellKind::BookGraveWingedDemon, Hand, Victim, DemonContact, false);
    AppendDetailPulse(Pillar, SpellKind::BookFirePillar, Hand, Victim, .30, true);
    AppendDetailWindup(Braided, SpellKind::FireBolt, Hand, Victim, .74);
    AppendDetailWindup(Repeat, SpellKind::FireBolt, Hand, Victim, .74);
    for (int32 I = 0; I < 128; ++I)
        AppendDetailPulse(Saturated, SpellKind::BookTimeLoop, Hand, Victim, .25, true);
    TestTrue(TEXT("A demon rakes the original victim across the chest"), Rake.Num() >= 3 &&
        Algo::AnyOf(Rake, [&](const FTransform& Mark)
        { return FVector::Dist(Mark.GetLocation(), Victim + FVector(0., 0., 90.)) < 45.; }));
    TestTrue(TEXT("A resisted demon leaves only a brief deflection"), Miss.Num() >= 1 && Miss.Num() <= 3);
    TestTrue(TEXT("A pillar erupts upward out of its impact"), Algo::AnyOf(Pillar, [&](const FTransform& Part)
        { return Part.GetLocation().Z > Victim.Z + 175.; }));
    TestTrue(TEXT("A fire bolt has particles on both sides of its flight axis"),
        Algo::AnyOf(Braided, [](const FTransform& Part) { return Part.GetLocation().Y > 10.; }) &&
        Algo::AnyOf(Braided, [](const FTransform& Part) { return Part.GetLocation().Y < -10.; }));
    if (TestEqual(TEXT("Repeating a render sample emits the same particle count"), Braided.Num(), Repeat.Num()))
        for (int32 Index = 0; Index < Braided.Num(); ++Index)
            TestTrue(TEXT("Repeating a render sample preserves the pose"), Braided[Index].Equals(Repeat[Index]));
    TestTrue(TEXT("Repeated casts share a hard detail limit per palette"),
        Saturated.Num() > 24 && Saturated.Num() <= 192);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentGraveHarvestVisualTest, "RegimentBattle.Effects.GraveManaHarvest",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentGraveHarvestVisualTest::RunTest(const FString&)
{
    using namespace RegimentMagicEffects;
    const FVector Body(0., 0., 25.);
    const FVector Necromancer(1000., 0., 137.);
    TArray<FTransform> Start, InFlight, Arriving, Finished;
    AppendGraveHarvest(Start, Body, Necromancer, 0.);
    AppendGraveHarvest(InFlight, Body, Necromancer, .5);
    AppendGraveHarvest(Arriving, Body, Necromancer, .93);
    AppendGraveHarvest(Finished, Body, Necromancer, 1.);
    if (TestEqual(TEXT("Each cloud has a bounded number of lobes"), Start.Num(), 7) &&
        TestFalse(TEXT("The cloud is visible during flight"), InFlight.IsEmpty()) &&
        TestFalse(TEXT("The cloud reaches the necromancer"), Arriving.IsEmpty()))
    {
        TestTrue(TEXT("The cloud begins at the casualty"), FVector::Dist(Start[0].GetLocation(), Body) < 15.);
        TestTrue(TEXT("The cloud arches above both endpoints"), InFlight[0].GetLocation().Z > Necromancer.Z + 50.);
        TestTrue(TEXT("The cloud contracts near the necromancer"),
            FVector::Dist(Arriving[0].GetLocation(), Necromancer) < 65. &&
            Arriving[0].GetScale3D().X < Start[0].GetScale3D().X);
    }
    TestTrue(TEXT("The cloud disappears once received"), Finished.IsEmpty());
    TestTrue(TEXT("The harvest batch uses black shading"), BatchColor(GraveHarvestBatch).GetLuminance() < .025f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMagicBookCoverageTest, "RegimentBattle.Effects.MagicBookCoverage",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMagicBookCoverageTest::RunTest(const FString& Parameters)
{
    using namespace RegimentMagicEffects;
    const auto Book = battle::AllBookSpells();
    TestEqual(TEXT("All source cards are connected"), int32(Book.size()), 85);
    for (const auto& Card : Book)
    {
        const FString Id(UTF8_TO_TCHAR(Card.id.data()));
        const auto* Visual = BookVisual(Card.spell);
        const bool bDedicated = Card.spell == battle::SpellKind::FireBolt || Card.spell == battle::SpellKind::GraveRaise;
        TestTrue(Id + TEXT(" has a rendering profile"), bDedicated || Visual != nullptr);
        TestTrue(Id + TEXT(" maps to a valid batch"), BatchIndex(Card.spell) >= 0 && BatchIndex(Card.spell) < BatchCount);
        if (Visual)
        {
            TArray<FTransform> Instances;
            RegimentBookMagic::AppendPulse(Instances, *Visual, FVector::ZeroVector, FVector(1000, 0, 0), .35, true);
            TestTrue(Id + TEXT(" draws an effect within its instance budget"), Instances.Num() >= 1 && Instances.Num() <= 24);
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMagicSilhouetteTest, "RegimentBattle.Effects.MagicSilhouettes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMagicSilhouetteTest::RunTest(const FString& Parameters)
{
    using namespace RegimentMagicEffects;
    using battle::SpellKind;
    const SpellKind Spells[] = {SpellKind::GraveRaise, SpellKind::GraveGloom, SpellKind::GraveSurge,
        SpellKind::FireBolt, SpellKind::FireRing, SpellKind::FireEdge,
        SpellKind::NatureSnare, SpellKind::NatureBark, SpellKind::NatureBear};
    const FVector Target(1200., -400., 70.);
    TArray<FTransform> Instances;
    for (int32 I = 0; I < UE_ARRAY_COUNT(Spells); ++I)
    {
        const SpellKind Spell = Spells[I];
        TestEqual(TEXT("Each school uses one mesh batch"), BatchIndex(Spell), I / 3);
        Instances.Reset();
        Instances.Add(FTransform::Identity);
        AppendPulse(Instances, Spell, Target, Target, .5);
        TestTrue(TEXT("Self-casts append at most twelve visible instances"),
            Instances.Num() >= 2 && Instances.Num() <= 13 && Instances[0].Equals(FTransform::Identity));
        for (const FTransform& Instance : Instances)
            TestTrue(TEXT("Self-cast transform remains valid"), Instance.IsValid() && Instance.GetScale3D().GetMin() > 0.);
        const int32 Count = Instances.Num();
        AppendPulse(Instances, Spell, Target, Target, 1.);
        TestEqual(TEXT("Finished pulse contributes no instances"), Instances.Num(), Count);
    }

    Instances.Reset();
    AppendWindup(Instances, SpellKind::FireBolt, FVector(55, -29, 151), Target, .74);
    if (!TestTrue(TEXT("Fire bolt has a head"), !Instances.IsEmpty()))
        return false;
    const FVector Head = Instances[0].GetLocation();
    TestTrue(TEXT("Bolt travels between units above the straight path"),
        FMath::IsNearlyEqual(Head.X, (55. + Target.X) * .5) && Head.Z > Target.Z + 150.);
    Instances.Reset();
    AppendPulse(Instances, SpellKind::GraveRaise, FVector::ZeroVector, Target, .4);
    TestEqual(TEXT("One soul hovers above the chosen body"), Instances.Num(), 1);
    Instances.Reset();
    AppendPulse(Instances, SpellKind::FireBolt, FVector::ZeroVector, Target, .90);
    TestTrue(TEXT("Impact converges on one fighter"), Instances.Num() >= 3 &&
        Instances.ContainsByPredicate([&](const FTransform& Spark)
        { return FVector::Dist2D(Target, Spark.GetLocation()) < 2.; }));
    Instances.Reset();
    AppendPulse(Instances, SpellKind::FireBolt, FVector::ZeroVector, Target, .90, false);
    TestTrue(TEXT("A resisted bolt breaks into five sparks with no hit flash"), Instances.Num() == 5 &&
        !Instances.ContainsByPredicate([&](const FTransform& Spark)
        { return FVector::Dist2D(Target, Spark.GetLocation()) < 2.; }));

    const FVector PosedHand(247., -155., 190.);
    Instances.Reset();
    AppendWindup(Instances, SpellKind::FireBolt, PosedHand, Target, .2);
    TestTrue(TEXT("The held ember uses the presented hand anchor"), Instances.Num() == 1 &&
        Instances[0].GetLocation().Equals(PosedHand));

    const FVector Corpse(400., 250., 0.);
    const FVector PosedLantern(23., -78., 45.);
    Instances.Reset();
    AppendWindup(Instances, SpellKind::GraveRaise, PosedLantern, Corpse, .1);
    TestTrue(TEXT("The soul starts inside the presented lantern"), Instances.Num() == 1 &&
        Instances[0].GetLocation().Equals(PosedLantern));
    Instances.Reset();
    AppendWindup(Instances, SpellKind::GraveRaise, FVector(-5, -37, 65), Corpse, .99);
    AppendPulse(Instances, SpellKind::GraveRaise, Corpse, Target, .2, false);
    AppendPulse(Instances, SpellKind::GraveRaise, Corpse, Target, .8, false);
    if (!TestEqual(TEXT("One soul at each of three sample times"), Instances.Num(), 3))
        return false;
    TestTrue(TEXT("Failed soul stays at the corpse and fades"), FVector::Dist2D(Instances[0].GetLocation(), Corpse) < 1. &&
        FVector::Dist2D(Instances[1].GetLocation(), Corpse) < 1. && FVector::Dist2D(Instances[2].GetLocation(), Corpse) < 1. &&
        Instances[2].GetScale3D().X < Instances[1].GetScale3D().X);
    Instances.Reset();
    AppendPulse(Instances, SpellKind::GraveRaise, Corpse, Target, .8, true);
    TestTrue(TEXT("Successful soul reaches the restored figure's new slot"), Instances.Num() == 1 &&
        FVector::Dist2D(Instances[0].GetLocation(), Target) < 1.);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMagicWallDispersalTest, "RegimentBattle.Effects.MagicWallDispersal",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMagicWallDispersalTest::RunTest(const FString&)
{
    const FVector Center(800, -500, 300);
    const FVector Extent(320, 55, 180);
    TArray<FTransform> Initial, Dispersing;
    RegimentMagicEffects::AppendWallDispersal(Initial, Center, Extent, 0.);
    RegimentMagicEffects::AppendWallDispersal(Dispersing, Center, Extent, .55);
    TestTrue(TEXT("Debris begins throughout the destroyed wall section"), Initial.Num() == 32 &&
        Algo::AllOf(Initial, [&](const FTransform& Part)
        {
            const FVector Offset = (Part.GetLocation() - Center).GetAbs();
            return Offset.X <= Extent.X + 1. && Offset.Y <= Extent.Y + 1. && Offset.Z <= Extent.Z + 1.;
        }));
    TestTrue(TEXT("Fragments visibly leave the wall footprint"), Algo::AnyOf(Dispersing, [&](const FTransform& Part)
    {
        return FMath::Abs(Part.GetLocation().Y - Center.Y) > Extent.Y + 60.;
    }));
    Dispersing.Reset();
    RegimentMagicEffects::AppendWallDispersal(Dispersing, Center, Extent, 1.);
    TestTrue(TEXT("Magic debris expires at the end of the pulse"), Dispersing.IsEmpty());
    return !HasAnyErrors();
}
#endif
