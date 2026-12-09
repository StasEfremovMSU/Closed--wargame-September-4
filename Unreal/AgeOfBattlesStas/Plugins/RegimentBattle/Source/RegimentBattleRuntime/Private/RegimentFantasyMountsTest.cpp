#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentFantasyMounts.h"

namespace
{
FBox FantasyMountPartBounds(const FRegimentAncientPart& Piece)
{
    return FBox(FVector(-.5), FVector(.5)).TransformBy(Piece.Transform);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFantasyMountTest, "RegimentBattle.Presentation.FantasyMounts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFantasyMountTest::RunTest(const FString& Parameters)
{
    using S = ERegimentHistoricalFigure;
    using M = ERegimentAncientMaterial;
    using P = ERegimentAncientPrimitive;
    using F = ERegimentAncientFeature;

    const auto Grave = BuildRegimentFantasyMount(S::GraveRider);
    const auto Orc = BuildRegimentFantasyMount(S::OrcRider);
    const auto Elf = BuildRegimentFantasyMount(S::ElfRider);

    for (const auto* Mount : {&Grave, &Orc, &Elf})
    {
        int32 GroundContacts = 0;
        for (const auto& Piece : Mount->Parts)
            GroundContacts += FMath::IsNearlyZero(FantasyMountPartBounds(Piece).Min.Z);
        TestEqual(TEXT("Every mount stands on four hooves"), GroundContacts, 4);
        TestTrue(TEXT("Geometry stays above the ground"), Mount->Bounds.Min.Z >= -0.01);
        TestTrue(TEXT("Crowd mount stays within its primitive budget"), Mount->Parts.Num() <= 60);
        TestTrue(TEXT("Neck and head face toward the formation front"), Mount->Parts.ContainsByPredicate(
            [](const FRegimentAncientPart& Piece) {
                return Piece.Feature == F::HorseHead && Piece.Transform.GetTranslation().X > 60.0;
            }));
    }

    for (const double Side : {-1.0, 1.0})
    {
        int32 ExposedRibSegments = 0;
        int32 FlightFeathers = 0;
        for (const auto& Piece : Grave.Parts)
        {
            const FVector Center = Piece.Transform.GetTranslation();
            if (Piece.Material == M::Ivory && Center.X > -40.0 && Center.X < 33.0 &&
                Center.Y * Side > 10.0 && Center.Z < 122.0)
                ++ExposedRibSegments;
        }
        for (const auto& Piece : Elf.Parts)
        {
            const FVector Center = Piece.Transform.GetTranslation();
            if (Piece.Material == M::Ivory && Center.Y * Side > 54.0 && Center.Z > 134.0)
                ++FlightFeathers;
        }
        TestTrue(TEXT("Grave horse has exposed ribs on both flanks"), ExposedRibSegments >= 6);
        TestTrue(TEXT("Pegasus carries multiple broad flight feathers on each wing"), FlightFeathers >= 4);
        TestTrue(TEXT("Aurochs horn tips extend beyond the skull on each flank"), Orc.Parts.ContainsByPredicate(
            [Side](const FRegimentAncientPart& Piece) {
                const FVector Center = Piece.Transform.GetTranslation();
                return Piece.Primitive == P::Taper && Piece.Material == M::Ivory &&
                    Center.X > 63.0 && Center.Y * Side > 32.0 && Center.Z > 143.0;
            }));
    }

    TestTrue(TEXT("Grave horse has ivory head armor"), Grave.Parts.ContainsByPredicate(
        [](const FRegimentAncientPart& Piece) {
            return Piece.Feature == F::HorseHead && Piece.Material == M::Ivory;
        }));
    TestTrue(TEXT("Aurochs has a broader silhouette"), Orc.Bounds.GetSize().Y > Grave.Bounds.GetSize().Y * 1.30);
    TestTrue(TEXT("Pegasus wing feathers span more than twice the width of the grave horse"),
        Elf.Bounds.GetSize().Y > Grave.Bounds.GetSize().Y * 2.0);

    const FVector PegasusSize = Elf.Bounds.GetSize();
    TestTrue(TEXT("Pegasus is 50 percent longer, wider and taller"),
        PegasusSize.Equals(FVector(307.3, 248.1, 302.8) * (1.5 / 1.3), .6));
    const auto MountedArcherPegasus = BuildRegimentHistoricalMount(S::ElfBowRider);
    TestTrue(TEXT("Mounted elf archers ride the enlarged Pegasus"),
        MountedArcherPegasus.Bounds.GetSize().Equals(PegasusSize));
    const auto AirborneMount = BuildRegimentHistoricalMount(S::ElfBowRider, true);
    const auto FarGround = BuildRegimentHistoricalProxy(S::ElfBowRider);
    const auto FarFlying = BuildRegimentHistoricalProxy(S::ElfBowRider, ERegimentSarissaRank::None, true);
    TestTrue(TEXT("Flying Pegasi spread their wings at both distances"), AirborneMount.Bounds.GetSize().Y > PegasusSize.Y * 1.3 &&
        FarFlying.Bounds.GetSize().Y > FarGround.Bounds.GetSize().Y * 1.3);
    TestEqual(TEXT("Pegasus rider keeps normal stature"), RegimentHistoricalFigureStature(S::ElfBowRider), 1.0);

    const S Styles[] = {S::GraveRider, S::OrcRider, S::ElfRider};
    const FRegimentAncientFigure* Mounts[] = {&Grave, &Orc, &Elf};
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Styles); ++Index)
    {
        const auto Tack = RegimentFantasyMountTack(Styles[Index]);
        if (!TestTrue(TEXT("Each fantasy mount supplies rider tack"), Tack.IsSet()))
            continue;
        TestTrue(TEXT("Saddle seat is centered and matches riding geometry"), Mounts[Index]->Parts.ContainsByPredicate(
            [&](const FRegimentAncientPart& Piece) {
                const FBox Bounds = FantasyMountPartBounds(Piece);
                return Piece.Material == M::Leather && Bounds.IsInsideXY(Tack->Seat) &&
                    FMath::IsNearlyEqual(Bounds.Max.Z, Tack->Seat.Z);
            }));
        TestTrue(TEXT("Right ankle is forward, below the saddle and to the right"),
            Tack->RightAnkle.X > Tack->Seat.X && Tack->RightAnkle.Y > 0.0 && Tack->RightAnkle.Z < Tack->Seat.Z);
        for (const double Side : {-1.0, 1.0})
        {
            const FVector Ankle(Tack->RightAnkle.X, Side * Tack->RightAnkle.Y, Tack->RightAnkle.Z);
            TestTrue(TEXT("Both mounted boots rest above their stirrups"), Mounts[Index]->Parts.ContainsByPredicate(
                [&](const FRegimentAncientPart& Piece) {
                    const FBox Bounds = FantasyMountPartBounds(Piece);
                    return Piece.Material == M::Iron && Bounds.IsInsideXY(Ankle) &&
                        FMath::IsNearlyEqual(Bounds.Max.Z, Ankle.Z - 5.0);
                }));
        }
    }

    const auto OrcTack = RegimentFantasyMountTack(S::OrcRider);
    const auto GraveTack = RegimentFantasyMountTack(S::GraveRider);
    if (OrcTack && GraveTack)
        TestTrue(TEXT("Aurochs saddle accommodates the scaled-up orc legs"),
            OrcTack->RightAnkle.Y >= GraveTack->RightAnkle.Y * 1.30);
    const auto PegasusTack = RegimentHistoricalRiderTack(S::ElfBowRider);
    TestTrue(TEXT("Pegasus seat rises with the mount while the rider keeps the same stirrup drop"),
        FMath::IsNearlyEqual(PegasusTack.Seat.Z, 228.) &&
        FMath::IsNearlyEqual(PegasusTack.Seat.Z - PegasusTack.RightAnkle.Z, 58.0));
    const FVector RightHip = PegasusTack.Seat + FVector(0, 13, 0);
    const auto Leg = SolveRegimentLimb(RightHip, PegasusTack.RightAnkle, 39, 38, FVector::ForwardVector);
    TestTrue(TEXT("An unscaled rider can reach the enlarged Pegasus stirrups"), Leg.End.Equals(PegasusTack.RightAnkle));
    TestTrue(TEXT("Crown rider keeps the ordinary horse"), BuildRegimentFantasyMount(S::CrownRider).Parts.IsEmpty());
    TestFalse(TEXT("Crown rider keeps ordinary horse tack"), RegimentFantasyMountTack(S::CrownRider).IsSet());
    return true;
}
#endif
