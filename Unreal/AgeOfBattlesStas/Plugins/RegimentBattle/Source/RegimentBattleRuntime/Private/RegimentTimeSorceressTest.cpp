#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/SkeletalMesh.h"
#include "RegimentAncientFigures.h"
#include "RegimentBookMagicVisuals.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTimeSorceressTest, "RegimentBattle.Graphics.ElfTimeSorceress",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTimeSorceressTest::RunTest(const FString&)
{
    using A = ERegimentFigureAnchor;
    using F = ERegimentAncientFeature;
    const auto Style = RegimentHistoricalProfile(TEXT("elf_time_sorceress"));
    TestTrue(TEXT("The sorceress resolves to her own caster profile"),
        Style != ERegimentHistoricalFigure::None && RegimentFantasyMageFigure(Style));
    const auto Dress = BuildRegimentHistoricalDress(Style);
    const auto Proxy = BuildRegimentHistoricalProxy(Style);
    TestTrue(TEXT("Both details keep two pointed ears"), Dress.Count(F::Ear) == 2 && Proxy.Count(F::Ear) == 2);
    TestTrue(TEXT("Both details use the uncovered sculpted face"), RegimentHistoricalHasCustomFace(Style));
    for (const A Anchor : {A::Head, A::Torso, A::LeftThigh, A::RightThigh, A::LeftShoulder, A::RightShoulder,
            A::LeftForearm, A::RightForearm})
        TestFalse(TEXT("Head, sleeves and split skirts have moving attachments"),
            RegimentHistoricalDressSegment(Dress, Anchor).Parts.IsEmpty());
    const auto Staff = BuildRegimentFantasyWeapon(Style);
    TestTrue(TEXT("Hand socket falls inside the hourglass staff"), Staff.Bounds.IsValid &&
        Staff.Bounds.Min.Z < -45. && Staff.Bounds.Max.Z > 100.);
    const auto Skiff = BuildRegimentElfTimeSkiff();
    TestTrue(TEXT("The skiff has two runners and a flat deck at sole height"), Skiff.bGenerateSimplifiedLod &&
        Skiff.Bounds.GetSize().X > 600. && Skiff.Bounds.GetSize().Y > 200. && Skiff.Bounds.Min.Z < -95. &&
        Skiff.Parts.ContainsByPredicate([](const FRegimentAncientPart& Part) {
            return Part.Primitive == ERegimentAncientPrimitive::BeveledBlock &&
                Part.Transform.GetScale3D().X >= 315. && FMath::IsNearlyZero(
                    Part.Transform.GetLocation().Z + .5 * Part.Transform.GetScale3D().Z);
        }));
    using namespace RegimentBookMagic;
    for (const TCHAR* Id : {TEXT("time_rift"), TEXT("time_loop"), TEXT("time_stasis"), TEXT("time_ghost_arrows"),
            TEXT("time_slow"), TEXT("time_winds"), TEXT("time_return"), TEXT("time_corridor")})
    {
        FSpellVisual Effect{};
        if (!TestTrue(FString(Id) + TEXT(" has a visible effect"), DescribeEffect(Id, Effect)))
            continue;
        const FVector Rest = CastingHand(Effect.Gesture, 0.);
        TestTrue(TEXT("Hand pulls back, releases, then returns"), Rest.Equals(CastingHand(Effect.Gesture, 1.)) &&
            FVector::Dist(CastingHand(Effect.Gesture, .38), CastingHand(Effect.Gesture, .67)) > 22.);
    }
    const auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/Mercenary_Captain.Mercenary_Captain"));
    if (!TestNotNull(TEXT("Officer mesh is available for attachment checks"), Mesh))
        return false;
    FRegimentFigureRig Rig(Mesh->GetRefSkeleton());
    if (!TestTrue(TEXT("Officer has a working figure rig"), Rig.IsValid()))
        return false;
    TArray<FTransform> Bones;
    FRegimentFigureAnchors RestAttachments, WalkAttachments, CastAttachments;
    FRegimentFigureMotion Motion;
    Motion.bElfTimeSorceress = true;
    const auto StaffAtRest = Rig.Evaluate(Motion, Bones, &RestAttachments);
    Motion.IdleBreath = .8;
    Motion.IdleSway = .6;
    const auto BreathingGrip = Rig.Evaluate(Motion, Bones);
    TestFalse(TEXT("Hourglass sways in the breathing hand"), StaffAtRest.Equals(BreathingGrip, .001));
    Motion.IdleBreath = Motion.IdleSway = 0.;
    Motion.GaitWeight = 1.f;
    Motion.StridePhase = UE_PI * .5f;
    Rig.Evaluate(Motion, Bones, &WalkAttachments);
    for (const A Anchor : {A::LeftThigh, A::RightThigh})
        TestTrue(TEXT("The caster keeps both feet planted while the skiff glides"),
            RestAttachments.At(Anchor).Equals(WalkAttachments.At(Anchor), .001));
    Motion.GaitWeight = 0.f;
    Motion.bCastingWithStaff = true;
    // The full-length staff makes even a small orientation jump obvious at its crown.
    for (double Progress : {.001, .999})
    {
        Motion.CastWeight = .00001;
        Motion.CastingHand = CastingHand(EGesture::TraceDial, Progress);
        const auto Boundary = Rig.Evaluate(Motion, Bones);
        const FVector Crown(0, 0, 107);
        TestTrue(TEXT("Entering and leaving the cast keeps the hourglass crown continuous"),
            FVector::Dist(Boundary.TransformPosition(Crown), StaffAtRest.TransformPosition(Crown)) < .1);
    }
    Motion.CastWeight = 1.;
    Motion.CastingHand = CastingHand(EGesture::TraceDial, .38);
    const auto Draw = Rig.Evaluate(Motion, Bones, &CastAttachments);
    Motion.CastingHand = CastingHand(EGesture::TraceDial, .67);
    const auto Release = Rig.Evaluate(Motion, Bones, &WalkAttachments);
    TestFalse(TEXT("Staff draws back then inclines toward the target"), Draw.Equals(Release, .01));
    TestFalse(TEXT("Casting cuff follows the releasing forearm"),
        CastAttachments.At(A::LeftForearm).Equals(WalkAttachments.At(A::LeftForearm), .001));
    Motion.CastWeight = 0.;
    TestTrue(TEXT("Recover returns the staff to the original hand pose"),
        StaffAtRest.Equals(Rig.Evaluate(Motion, Bones), .001));
    return true;
}
#endif
