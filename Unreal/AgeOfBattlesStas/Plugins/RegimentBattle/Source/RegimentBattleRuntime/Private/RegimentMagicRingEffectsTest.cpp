#include "RegimentMagicRingEffects.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

namespace
{
FRegimentMagicRingCue ExampleRing()
{
    FRegimentMagicRingCue Cue;
    Cue.bActive = true;
    Cue.Caster = {9};
    Cue.DueTick = 120;
    Cue.Phase = 1.f;
    Cue.Center = FVector(1000, 2000, 90);
    for (int32 Index = 0; Index < RegimentMagicRing::StrandCount; ++Index)
    {
        const double Angle = Index * 2. * UE_PI / RegimentMagicRing::StrandCount;
        Cue.Anchors[Index] = Cue.Center + FVector(370. * FMath::Cos(Angle), 370. * FMath::Sin(Angle), 115.);
    }
    return Cue;
}

int32 InstanceCount(const TArray<FTransform>* Batches)
{
    int32 Total = 0;
    for (int32 Index = 0; Index < RegimentMagicRing::BatchCount; ++Index)
        Total += Batches[Index].Num();
    return Total;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMagicRingGeometry, "RegimentBattle.Effects.MagicRing.Geometry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMagicRingGeometry::RunTest(const FString&)
{
    using namespace RegimentMagicRing;
    auto Cue = ExampleRing();
    TArray<FTransform> First[BatchCount], Repeat[BatchCount], Grave[BatchCount], Release[BatchCount], Faded[BatchCount];
    Append(First, Cue);
    Append(Repeat, Cue);
    auto EarlierCue = Cue;
    EarlierCue.Phase = .92f;
    TArray<FTransform> Earlier[BatchCount];
    Append(Earlier, EarlierCue);
    for (int32 Index = 0; Index < StrandCount; ++Index)
    {
        if (TestFalse(TEXT("Each mage gets a colored strand"), First[Index].IsEmpty()))
        {
            const FVector Start = First[Index][0].GetLocation() - Cue.Anchors[Index];
            TestTrue(TEXT("First wrap starts beside its mage below shoulder height"),
                Start.Size2D() < 80. && Start.Z < 20.);
            const auto& Strand = First[Index];
            const double CrestHeight = Strand.Last().GetLocation().Z - Cue.Center.Z;
            TestTrue(TEXT("Each full-power strand rises about twenty metres"),
                CrestHeight > 1950. && CrestHeight < 2200.);
            TestTrue(TEXT("The opening coil stays wrapped around its mage's hand"),
                Strand.Num() >= 6 && (Strand[5].GetLocation() - Cue.Anchors[Index]).Size2D() < 80. &&
                Strand[5].GetLocation().Z - Cue.Anchors[Index].Z < 70.);

            const double OpeningWidth = 76. * Strand[0].GetScale3D().Y;
            const double BodyWidth = 76. * Strand[Strand.Num() / 2].GetScale3D().Y;
            const double CrestWidth = 76. * Strand.Last().GetScale3D().Y;
            TestTrue(TEXT("The ribbon is broad from the opening coil through the tapered crest"),
                OpeningWidth >= 27. && BodyWidth >= 75. && BodyWidth <= 90. &&
                CrestWidth >= 27. && CrestWidth < BodyWidth * .6);
            TestTrue(TEXT("The broad ribbon has a visible bevel in depth"),
                100. * Strand[Strand.Num() / 2].GetScale3D().Z >= 20.);
            if (TestFalse(TEXT("The earlier ribbon remains visible"), Earlier[Index].IsEmpty()))
                TestTrue(TEXT("A gust moves the upper streams sideways as they grow"),
                    FVector::Dist2D(Earlier[Index].Last().GetLocation(), Strand.Last().GetLocation()) > 140.);

            for (int32 Part = Strand.Num() / 2; Part + 1 < Strand.Num(); ++Part)
            {
                const FTransform& Link = Strand[Part];
                const FTransform& NextLink = Strand[Part + 1];
                const FVector Separation = NextLink.GetLocation() - Link.GetLocation();
                const FVector Along = Separation.GetSafeNormal();
                const double Reach = 42.5 * (FVector::DotProduct(Link.GetRotation().GetAxisX(), Along) *
                    Link.GetScale3D().X + FVector::DotProduct(NextLink.GetRotation().GetAxisX(), Along) *
                    NextLink.GetScale3D().X);
                TestTrue(TEXT("Adjacent upper ribbon links overlap along the climb"), Reach > Separation.Size());
            }
        }
        for (int32 Other = 0; Other < Index; ++Other)
            TestFalse(TEXT("Human schools use distinguishable colors"), BatchColor(Index).Equals(BatchColor(Other), .08f));
    }
    TestTrue(TEXT("Motes separate from the colored ribbons above the hands"), First[AshBatch].Num() >= StrandCount &&
        First[AshBatch].Last().GetLocation().Z > Cue.Center.Z + 1200.);
    if (TestEqual(TEXT("Both weave crossings get two accent links"), First[AccentBatch].Num(), 4))
    {
        TestTrue(TEXT("Weave accents have the scale of the surrounding broad ribbons"),
            First[AccentBatch][0].GetScale3D().Z >= .85 && First[AccentBatch][1].GetScale3D().X >= .7);
        TestTrue(TEXT("The second crossing is higher in the braid"),
            First[AccentBatch][2].GetLocation().Z > First[AccentBatch][0].GetLocation().Z + 250.);
    }
    TestTrue(TEXT("The complete ring fits the instance budget"), InstanceCount(First) <= InstanceBudget);
    for (int32 Batch = 0; Batch < BatchCount; ++Batch)
        if (TestEqual(TEXT("Identical samples produce the same instance count"), First[Batch].Num(), Repeat[Batch].Num()))
            for (int32 Index = 0; Index < First[Batch].Num(); ++Index)
                TestTrue(TEXT("Identical samples reproduce every instance"), First[Batch][Index].Equals(Repeat[Batch][Index]));

    Cue.bGrave = true;
    Append(Grave, Cue);
    for (int32 Index = 0; Index < StrandCount; ++Index)
        TestTrue(TEXT("Grave ring has no colored school strands"), Grave[Index].IsEmpty());
    TestTrue(TEXT("The black strands have a distinguishable gray edge"), BatchColor(DarkBatch).GetLuminance() < .03f &&
        BatchColor(EdgeBatch).GetLuminance() > BatchColor(DarkBatch).GetLuminance() + .04f);
    TestTrue(TEXT("All dark strand segments have an edge"), Grave[DarkBatch].Num() > 0 &&
        Grave[DarkBatch].Num() == Grave[EdgeBatch].Num());
    if (TestFalse(TEXT("Grave ring leaves ash"), Grave[AshBatch].IsEmpty()))
        TestTrue(TEXT("Ash flecks grow with the dark ribbons"), Grave[AshBatch][0].GetScale3D().Z >= .18);
    if (!Grave[DarkBatch].IsEmpty() && !Grave[EdgeBatch].IsEmpty())
    {
        const FTransform& Dark = Grave[DarkBatch][0];
        const FVector EdgeOffset = Grave[EdgeBatch][0].GetLocation() - Dark.GetLocation();
        const double DarkWidth = 76. * Dark.GetScale3D().Y;
        TestTrue(TEXT("The gray edge follows the broad ribbon's outside rim"),
            FVector::DotProduct(EdgeOffset, Dark.GetRotation().GetAxisY()) > DarkWidth * .4 &&
            EdgeOffset.Size() < DarkWidth * .55);
    }
    TestTrue(TEXT("Grave edges and ash share the instance budget"), InstanceCount(Grave) <= InstanceBudget);
    if (TestFalse(TEXT("Grave ring has a dark column"), Grave[DarkBatch].IsEmpty()))
        TestTrue(TEXT("The dark column rises far above the colored braid"),
            Grave[DarkBatch].Last().GetLocation().Z > Cue.Center.Z + 3500.);

    Cue.bReleased = true;
    Cue.Phase = float(ReleaseSeconds * .65);
    Append(Release, Cue);
    if (TestFalse(TEXT("Dark streams remain visible late in the release"), Release[DarkBatch].IsEmpty()) &&
        !Grave[DarkBatch].IsEmpty())
    {
        TestTrue(TEXT("Released streams rise from the frozen anchors"),
            Release[DarkBatch][0].GetLocation().Z > Grave[DarkBatch][0].GetLocation().Z);
        // The base retracts during release, so the first links sample different parts of the ribbon.
        const auto Broadest = [](const TArray<FTransform>& Links)
        {
            double Width = 0.;
            for (const FTransform& Link : Links)
                Width = FMath::Max(Width, Link.GetScale3D().Y);
            return Width;
        };
        TestTrue(TEXT("The broadest part of the released ribbon narrows as it fades"),
            Broadest(Release[DarkBatch]) < .5 * Broadest(Grave[DarkBatch]));
    }
    Cue.Phase = float(ReleaseSeconds);
    Append(Faded, Cue);
    TestEqual(TEXT("The release disappears at the end of its duration"), InstanceCount(Faded), 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMagicRingPhase, "RegimentBattle.Effects.MagicRing.Phase",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMagicRingPhase::RunTest(const FString&)
{
    using namespace RegimentMagicRing;
    auto Cue = ExampleRing();
    TestEqual(TEXT("Preparation starts 20 steps before release"), EffectPhase(Cue, 100, 0.), 0.f);
    TestTrue(TEXT("Preparation samples fractional steps at two thirds of the previous speed"),
        FMath::IsNearlyEqual(EffectPhase(Cue, 110, .5), .35f));
    Cue.bReleased = true;
    TestTrue(TEXT("The ring finishes growing after the simulation resolves the spell"),
        FMath::IsNearlyEqual(EffectPhase(Cue, 125, 0.), -.25f));
    TestTrue(TEXT("Ring release follows the extended preparation"),
        FMath::IsNearlyEqual(EffectPhase(Cue, 133, .5), .175f));
    TestTrue(TEXT("Ring release time clamps to 1.05 seconds"),
        FMath::IsNearlyEqual(EffectPhase(Cue, 180, 0.), 1.05f));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMagicRingLifecycle, "RegimentBattle.Effects.MagicRing.Lifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMagicRingLifecycle::RunTest(const FString&)
{
    using RegimentMagicRing::UpdateCues;
    const auto First = ExampleRing();
    TArray<FRegimentMagicRingCue> Cues{First};
    UpdateCues(Cues, {});
    TestTrue(TEXT("Interrupted windup clears when the battle ends"), Cues.IsEmpty());

    battle::BattleEvent Resolved;
    Resolved.kind = battle::EventKind::SpellResolved;
    Resolved.source = First.Caster;
    Resolved.due_tick = First.DueTick;
    Resolved.hit = false;
    Resolved.reason = "spell failed";

    Cues.Add(First);
    UpdateCues(Cues, {}, {&Resolved, 1});
    if (!TestEqual(TEXT("A matched resisted release still starts the tail on the terminal step"), Cues.Num(), 1))
        return false;
    TestTrue(TEXT("Release keeps the pre-step anchors"), Cues[0].bReleased && Cues[0].Anchors[0].Equals(First.Anchors[0]));
    UpdateCues(Cues, {});
    TestEqual(TEXT("A terminal battle preserves the release tail"), Cues.Num(), 1);

    auto Next = ExampleRing();
    Next.Caster = {13};
    Next.DueTick = First.DueTick + 21;
    UpdateCues(Cues, {Next});
    TestEqual(TEXT("The next windup appears alongside the old tail"), Cues.Num(), 2);
    UpdateCues(Cues, {Next}, {&Resolved, 1});
    TestTrue(TEXT("An older resolution does not release the new windup"),
        Cues.Num() == 2 && !Cues[1].bReleased && Cues[1].Caster == Next.Caster && Cues[1].DueTick == Next.DueTick);

    Resolved.source = Next.Caster;
    Resolved.due_tick = Next.DueTick;
    Resolved.reason = "spell cancelled";
    UpdateCues(Cues, {}, {&Resolved, 1});
    TestTrue(TEXT("A matched cancellation clears without affecting the other tail"),
        Cues.Num() == 1 && Cues[0].bReleased && Cues[0].Caster == First.Caster);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMagicRingConcurrentCasts, "RegimentBattle.Effects.MagicRing.ConcurrentCasts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMagicRingConcurrentCasts::RunTest(const FString&)
{
    using namespace RegimentMagicRing;
    using School = battle::MagicSchool;
    using Spell = battle::SpellKind;
    battle::World World;
    World.tick = 100;
    constexpr School Schools[] = {School::Fire, School::Air, School::Nature, School::Water, School::Illusion};
    for (int32 Index = 0; Index < 16; ++Index)
    {
        const battle::UnitId Id{uint64(Index + 1)};
        auto& Unit = World.units.emplace_back();
        Unit.id = Id;
        Unit.independent_team = Index / 5;
        Unit.pose.position = {float(Index * 2), 0.f, 0.f};
        auto& Officer = World.officers.emplace_back(battle::OfficerSpec{{Id.value}, Id, 1});
        Officer.magic_school = Index >= 10 && Index < 15 ? School::Grave : Schools[Index % 5];
        Officer.magic_circle = Index < 15;
    }
    const auto AddCast = [&](uint64 Caster, Spell Kind, uint64 Due, bool bAutomatic)
    {
        auto& Cast = World.magic_casts.emplace_back();
        Cast.caster = {Caster};
        Cast.spell = Kind;
        Cast.due_tick = Due;
        Cast.automatic = bAutomatic;
    };
    AddCast(1, Spell::FireBolt, 111, true);
    AddCast(7, Spell::BookAirTeleport, 119, false);
    AddCast(11, Spell::BookGraveMagicNet, 119, true);
    AddCast(12, Spell::GraveGloom, 116, true);
    AddCast(16, Spell::FireBolt, 115, false);
    const auto Ground = [](const battle::Vec3& Point) { return FVector(Point.x * 100., Point.y * 100., 0.); };
    TArray<FRegimentMagicRingCue> Cues;
    UpdateCues(Cues, CollectWindups(World, Ground));
    if (!TestEqual(TEXT("Basic spells and rituals cast from either ring each have a cue"), Cues.Num(), 4))
        return false;
    TestTrue(TEXT("Ring of Death retains its black ritual"), Cues[2].bGrave);
    TestTrue(TEXT("A Grave school spell also raises a black column"), Cues[3].bGrave);
    TestFalse(TEXT("Basic school cast in the Ring of Power uses the colored braid"), Cues[0].bGrave);
    TestTrue(TEXT("Each ring has its own world-space center"), Cues[0].Center.X < Cues[1].Center.X);
    const auto First = Cues[0];
    const auto Second = Cues[1];

    World.units[1].alive = false;
    const auto PartialWindups = CollectWindups(World, Ground);
    TestTrue(TEXT("A basic spell from a surviving Ring of Power mage keeps all five strands"),
        PartialWindups.Num() == 4 && !PartialWindups[0].Anchors[1].Equals(First.Anchors[1]));
    World.units[1].alive = true;

    battle::BattleEvent Resisted;
    Resisted.kind = battle::EventKind::SpellResolved;
    Resisted.source = First.Caster;
    Resisted.due_tick = First.DueTick;
    Resisted.reason = "spell failed";
    Resisted.hit = false;
    World.tick = First.DueTick;
    World.units[0].pose.position.x += 50.f;
    World.units[6].pose.position.y += 1.f;
    UpdateCues(Cues, CollectWindups(World, Ground), {&Resisted, 1});
    TestTrue(TEXT("Resistance freezes the releasing cast's own last anchor"),
        Cues.Num() == 4 && Cues[0].bReleased && Cues[0].Anchors[0].Equals(First.Anchors[0]));
    TestTrue(TEXT("The other cast stays in windup and follows its mage"),
        Cues.Num() == 4 && !Cues[1].bReleased && !Cues[1].Anchors[0].Equals(Second.Anchors[0]));

    World.tick = Second.DueTick;
    battle::BattleEvent Resolved = Resisted;
    Resolved.source = Second.Caster;
    Resolved.due_tick = Second.DueTick;
    Resolved.reason = "spell succeeded";
    Resolved.hit = true;
    battle::BattleEvent Cancelled = Resolved;
    Cancelled.source = {11};
    Cancelled.reason = "spell cancelled";
    const battle::BattleEvent Events[] = {Resolved, Cancelled};
    UpdateCues(Cues, CollectWindups(World, Ground), Events);
    if (!TestEqual(TEXT("Two visual releases remain while a cancelled cast disappears"), Cues.Num(), 2))
        return false;
    SamplePhases(Cues, World.tick + 15, .5);
    TestTrue(TEXT("The earlier and later releases advance on independent clocks"), Cues[0].Phase > Cues[1].Phase);
    TArray<FTransform> Combined[BatchCount], Single[BatchCount];
    Append(Single, Cues[0]);
    for (const auto& Cue : Cues)
        Append(Combined, Cue);
    TestTrue(TEXT("The shared mesh batches receive both active columns"), InstanceCount(Combined) > InstanceCount(Single));
    const auto Feedback = SelectFeedbackCue(Cues, {});
    TestTrue(TEXT("Concurrent visual releases choose a single manual feedback cue"), Feedback.Caster == Second.Caster);
    TestTrue(TEXT("An existing wind reaction keeps ownership while its visual tail is active"),
        SelectFeedbackCue(Cues, Cues[0]).Caster == First.Caster);
    SamplePhases(Cues, World.tick + 25, .0);
    TestTrue(TEXT("The earlier tail expires before the later tail"), Cues.Num() == 1 && Cues[0].Caster == Second.Caster);
    SamplePhases(Cues, World.tick + 100, .0);
    TestTrue(TEXT("Both release tails eventually expire"), Cues.IsEmpty());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMagicRingPalette, "RegimentBattle.Effects.MagicRing.Palette",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMagicRingPalette::RunTest(const FString&)
{
    using School = battle::MagicSchool;
    const auto Batches = RegimentMagicRing::HumanColorBatches(
        {School::Fire, School::Fire, School::Nature, School::Air, School::Illusion});
    const int32 Expected[] = {0, 3, 1, 2, 4};
    for (int32 Index = 0; Index < RegimentMagicRing::StrandCount; ++Index)
        TestEqual(TEXT("Duplicate Fire takes the remaining color after matching distinct schools"), Batches[Index], Expected[Index]);
    return true;
}
#endif
