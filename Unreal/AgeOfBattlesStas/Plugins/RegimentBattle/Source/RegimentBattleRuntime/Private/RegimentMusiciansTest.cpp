#include "RegimentMusicians.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/SkeletalMesh.h"
#include "Math/TranslationMatrix.h"
#include "RegimentAncientFigures.h"
#include "RegimentBattleAudio.h"
#include "RegimentEraCatalog.h"
#include "RegimentHeroism.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMusicianHeroCueTest, "RegimentBattle.Presentation.AncientMusicianHeroCue",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMusicianHeroCueTest::RunTest(const FString&)
{
    RegimentHeroism::FResponse Hero;
    Hero.Start = 100;
    Hero.Musician = {8};
    // The renderer advances directly past both signal ticks (103 and 113).
    // Simulation stops at 119. Subsequent samples advance only the hero clock.
    TestTrue(TEXT("Audio still signals on both exact beats"), Hero.MusicianSignalAt(103) && Hero.MusicianSignalAt(113));
    TestFalse(TEXT("A skipped beat is silent at the next presentation tick"), Hero.MusicianSignalAt(105));
    TestEqual(TEXT("First sample two ticks after the missed beat is half raised"), Hero.MusicianPlayingWeight(105), .5);
    constexpr battle::Tick BattleEnd = 119;
    TestTrue(TEXT("A skipped second signal still requests a posed frame"), Hero.HasPoseAt(BattleEnd + 2, true));
    TestEqual(TEXT("Second signal is fully raised after battle end"), Hero.MusicianPlayingWeight(BattleEnd + 2), 1.);
    const double Fading = Hero.MusicianPlayingWeight(BattleEnd + 15);
    TestTrue(TEXT("Post-battle presentation keeps resampling the fading musician"), Hero.HasPoseAt(BattleEnd + 15, true) &&
        Hero.NeedsTimeAt(BattleEnd + 15, true) && Fading > 0. && Fading < .5);
    TestFalse(TEXT("Other eras retain their original pose duration"), Hero.HasPoseAt(BattleEnd + 15));
    TestFalse(TEXT("The final release ends at hero tick 137"), Hero.HasPoseAt(BattleEnd + 18, true));
    TestEqual(TEXT("A fixed simulation clock cannot freeze the heroic pose"), Hero.MusicianPlayingWeight(BattleEnd + 18), 0.);
    Hero.Musician = {};
    TestEqual(TEXT("A response without a musician has no playing pose"), Hero.MusicianPlayingWeight(105), 0.);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMusicianInstrumentTest, "RegimentBattle.Presentation.MusicianInstruments",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMusicianInstrumentTest::RunTest(const FString&)
{
    using E = ERegimentInstrument;
    using RegimentMusicians::Instrument;

    const auto* Captain = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/Mercenary_Captain.Mercenary_Captain"));
    if (!TestNotNull(TEXT("Ancient captain skeleton"), Captain))
        return false;
    const auto& Skeleton = Captain->GetRefSkeleton();
    const FRegimentFigureRig Rig(Skeleton);
    const double MeshScale = 165. / (2. * Captain->GetBounds().BoxExtent.Z);
    const FTransform World(FRotator(3, 83, -5), FVector(900, -310, 50), FVector(MeshScale));
    const auto BoneWorld = [&](const TArray<FTransform>& Pose, const TCHAR* Name)
    {
        FTransform Bone = FTransform::Identity;
        for (int32 I = Skeleton.FindBoneIndex(Name); I != INDEX_NONE; I = Skeleton.GetParentIndex(I))
            Bone *= Pose[I];
        return World.TransformPosition(Bone.GetLocation());
    };
    struct FWindCase { E Model; FVector Left, Right, Mouthpiece; };
    for (const FWindCase& Wind : {FWindCase{E::RomanCornu, {14.46, 0, 12.54}, {.21, 0, 1.79}, {46, -14, 45}},
        FWindCase{E::Horn, {-10, 0, -8}, {-22, 0, -5.23}, {-37, -14, 21}},
        FWindCase{E::Aulos, {4, -9, -1}, {4, 9, -1}, {-28, 0, 2}},
        FWindCase{E::StraightTrumpet, {-4, 0, 0}, {-18, 0, 0}, {-36, 0, 0}},
        FWindCase{E::Carnyx, {0, 0, -47}, {0, 0, -58}, {-11, 0, -64}},
        FWindCase{E::WarConch, {12, -5, -3}, {-10, 0, 0}, {-16, 0, 0}}})
    {
        const auto Model = RegimentMusicians::Build(Wind.Model, true);
        double CarryToFace = 0.;
        for (const double Playing : {0., .25, .45, .65, .85, 1.})
        {
            FRegimentFigureMotion Motion;
            Motion.StridePhase = 1.3f;
            Motion.GaitWeight = Playing == .45 ? .8f : 0.f;
            Motion.IdleBreath = Playing == 0. ? .6 : 0.;
            TArray<FTransform> Pose;
            FRegimentFigureAnchors Anchors;
            const auto Hold = RegimentMusicians::AncientWindHold(Wind.Model, Playing);
            if (!TestTrue(TEXT("The ancient wind has a playing pose"), Hold.IsSet()))
                return false;
            Motion.InstrumentHold = &Hold.GetValue();
            Motion.InstrumentScale = 1. / MeshScale;
            const auto Prop = Rig.Evaluate(Motion, Pose, &Anchors) * World;
            const auto Bounds = Captain->GetBounds();
            const auto Dressed = RegimentHistoricalDressPose(World, Rig.GetMeshForwardYaw(),
                (Bounds.BoxExtent.Z - Bounds.Origin.Z) * MeshScale, 165.);
            const bool bCuirass = Wind.Model == E::RomanCornu || Wind.Model == E::Horn;
            if (bCuirass)
            {
                const auto Dress = BuildRegimentHistoricalDress(Wind.Model == E::RomanCornu
                    ? ERegimentHistoricalFigure::Legionary : ERegimentHistoricalFigure::Punic);
                const auto Cuirass = Dressed.GetRelativeTransform(World) * Anchors.At(ERegimentFigureAnchor::Torso) * World;
                double MinGap = TNumericLimits<double>::Max();
                const int32 TubeCount = Wind.Model == E::RomanCornu ? 9 : 3;
                for (int32 I = 0; I < Model.Parts.Num(); ++I)
                {
                    // Test the main tubing and the two segments bending back towards the mouth.
                    if (I >= TubeCount && I < Model.Parts.Num() - 2)
                        continue;
                    const auto& Tube = Model.Parts[I].Transform;
                    for (int32 Sample = 0; Sample <= 8; ++Sample)
                    {
                        const FVector Point = Cuirass.InverseTransformPosition(Prop.TransformPosition(
                            Tube.TransformPosition(FVector(0, 0, Sample / 8. - .5))));
                        for (const auto& Plate : Dress.Parts)
                        {
                            const auto& T = Plate.Transform;
                            if (Plate.Anchor != ERegimentFigureAnchor::Torso || T.GetLocation().Z < 70. || T.GetLocation().Z > 130.)
                                continue;
                            const FVector Local = T.GetRotation().UnrotateVector(Point - T.GetLocation());
                            const FVector Half = T.GetScale3D() * .5;
                            const double Gap = FMath::Sqrt(FBox(-Half, Half).ComputeSquaredDistanceToPoint(Local)) - Tube.GetScale3D().X * .5;
                            MinGap = FMath::Min(MinGap, Gap);
                        }
                    }
                }
                TestTrue(FString::Printf(TEXT("Wind %d at %.2f tube clears cuirass by %.2f cm"),
                    int32(Wind.Model), Playing, MinGap), MinGap >= 0.);
            }
            const double LeftGap = FVector::Dist(BoneWorld(Pose, TEXT("hand_L")), Prop.TransformPosition(Wind.Left));
            const double RightGap = FVector::Dist(BoneWorld(Pose, TEXT("hand_R")), Prop.TransformPosition(Wind.Right));
            TestTrue(FString::Printf(TEXT("Wind %d at %.2f left gap %.3f cm"), int32(Wind.Model), Playing, LeftGap), LeftGap < .5);
            TestTrue(FString::Printf(TEXT("Wind %d at %.2f right gap %.3f cm"), int32(Wind.Model), Playing, RightGap), RightGap < .5);
            const auto Head = Dressed.GetRelativeTransform(World) * Anchors.At(ERegimentFigureAnchor::Head) * World;
            const FVector Face = bCuirass ? Head.TransformPosition(FVector(17, 0, 137)) : BoneWorld(Pose, TEXT("spine_006"));
            const double FaceDistance = FVector::Dist(Face, Prop.TransformPosition(Wind.Mouthpiece));
            if (Playing == 0.)
            {
                CarryToFace = FaceDistance;
                for (const auto Style : {ERegimentHistoricalFigure::Legionary, ERegimentHistoricalFigure::RomanCavalry})
                {
                    const auto Proxy = BuildRegimentAncientMusicianProxy(Style, *Hold, Model);
                    const bool bRider = Style == ERegimentHistoricalFigure::RomanCavalry;
                    const auto Tack = RegimentHistoricalRiderTack(Style);
                    const FVector Shoulder(bRider ? Tack.Seat.X : 0., 0., 123. + (bRider ? RegimentHistoricalSeatOffset(Style) : 0.));
                    TestTrue(TEXT("The musician wears the same fitted shell at proxy distance"),
                        Proxy.Parts.ContainsByPredicate([&](const auto& Piece)
                        {
                            return Piece.Primitive == ERegimentAncientPrimitive::HelmetDome &&
                                FMath::IsNearlyEqual(Piece.Transform.TransformPosition(FVector(0, 0, -.5)).Z,
                                    Shoulder.Z + 31., .01);
                        }));
                    for (const auto Grip : {Wind.Left, Wind.Right})
                    {
                        const FVector Contact = Shoulder + Hold->FromShoulders.TransformPosition(Grip);
                        TestTrue(TEXT("Proxy palm is centered on its grip"), Proxy.Parts.ContainsByPredicate([&](const auto& Part)
                        {
                            return Part.Material == ERegimentAncientMaterial::Skin && Part.Transform.GetLocation().Equals(Contact, .5);
                        }));
                        TestTrue(TEXT("Instrument geometry meets the proxy palm"), Proxy.Parts.ContainsByPredicate([&](const auto& Part)
                        {
                            return (Part.Material == ERegimentAncientMaterial::Wood || Part.Material == ERegimentAncientMaterial::Bronze ||
                                Part.Material == ERegimentAncientMaterial::Ivory || Part.Material == ERegimentAncientMaterial::Linen) &&
                                Part.Transform.InverseTransformPosition(Contact).GetAbsMax() <= .501;
                        }));
                    }
                }
            }
            else if (Playing == 1.)
                TestTrue(FString::Printf(TEXT("Wind %d raises mouthpiece to head (%.1f to %.1f cm)"), int32(Wind.Model), CarryToFace, FaceDistance),
                    FaceDistance < CarryToFace && FaceDistance < (bCuirass ? 5. : 25.));
        }
    }
    for (int32 Phase = 0; Phase < 6; ++Phase)
    {
        FRegimentFigureMotion Motion;
        Motion.GaitWeight = Phase == 1 ? .9f : 0.f;
        Motion.StridePhase = 1.3f;
        Motion.bParrying = Phase == 2;
        Motion.AttackPhase = Phase == 4 ? .58f : 0.f;
        Motion.bMounted = Phase == 5;
        Motion.StaggerRecoil = Phase == 3 ? FVector(-.4,.2,0.) : FVector::ZeroVector;
        FRegimentFigureAnchors Anchors;
        TArray<FTransform> Pose;
        Rig.Evaluate(Motion, Pose, &Anchors);
        const auto Shield = Rig.HandShieldPose(Anchors, 1. / MeshScale) * World;
        TestTrue(TEXT("The shield's inner handle meets the posed left hand"),
            BoneWorld(Pose, TEXT("hand_L")).Equals(Shield.TransformPosition(RegimentShieldGrip), .1));
    }

    TestTrue(TEXT("Spartan foot use double reeds"), Instrument(TEXT("ancient"), TEXT("sparta"), false) == E::Aulos);
    TestTrue(TEXT("Roman foot use a cornu"), Instrument(TEXT("ancient"), TEXT("rome"), false) == E::RomanCornu);
    TestTrue(TEXT("The Egyptian trumpet has a straight body"), Instrument(TEXT("ancient"), TEXT("egypt"), false) == E::StraightTrumpet);
    TestFalse(TEXT("Saddle-mounted kettles keep their rack attachment"), RegimentMusicians::AncientWindHold(E::KettleDrums, 1.).IsSet());
    TestTrue(TEXT("Parthian horse use percussion"), Instrument(TEXT("ancient"), TEXT("parthians"), true) == E::KettleDrums);
    TestTrue(TEXT("Gallia uses a carnyx on foot"), Instrument(TEXT("ancient"), TEXT("gauls"), false) == E::Carnyx);
    TestTrue(TEXT("Ottoman foot use reeds"), Instrument(TEXT("renaissance"), TEXT("ottomans"), false) == E::Zurna);
    TestTrue(TEXT("Ottoman horse use mounted drums"), Instrument(TEXT("renaissance"), TEXT("ottomans"), true) == E::KettleDrums);
    TestTrue(TEXT("Japanese horse use a horagai"), Instrument(TEXT("sengoku"), TEXT("takeda"), true) == E::Horagai);
    TestTrue(TEXT("Sweden uses a side drum on foot"), Instrument(TEXT("great_northern_war"), TEXT("sweden"), false) == E::Drum);
    TestTrue(TEXT("British foot use a fife"), Instrument(TEXT("napoleonic"), TEXT("britain"), false) == E::Fife);
    TestTrue(TEXT("British mounted use a trumpet"), Instrument(TEXT("napoleonic"), TEXT("britain"), true) == E::Trumpet);
    for (bool bMounted : {false, true})
    {
        TestTrue(TEXT("Royal musicians carry trumpets"), Instrument(TEXT("magical_medieval"), TEXT("humans"), bMounted) == E::Trumpet);
        TestTrue(TEXT("Legion musicians carry cornu"), Instrument(TEXT("magical_medieval"), TEXT("undead"), bMounted) == E::RomanCornu);
    }
    const E FootElf = Instrument(TEXT("magical_medieval"), TEXT("elves"), false);
    TestTrue(TEXT("Mounted elven musicians keep the flute"),
        Instrument(TEXT("magical_medieval"), TEXT("elves"), true) == E::ElvenFlute);
    TestTrue(TEXT("The foot musician's horn keeps the existing musical signal"),
        FootElf == E::ElvenHorn && RegimentMusicians::Signal(FootElf) == ERegimentSound::FifeSignal);
    const auto Horn = RegimentMusicians::Build(FootElf);
    TestTrue(TEXT("The horn has a grip at the mesh origin and a wide bell"),
        Horn.Bounds.IsInside(FVector::ZeroVector) && Horn.Bounds.GetSize().Y > 18.);
    TestTrue(TEXT("Orc foot musicians wear paired drums"),
        Instrument(TEXT("magical_medieval"), TEXT("orcs"), false) == E::OrcDrums);
    TestTrue(TEXT("Orc horse musicians retain saddle-mounted percussion"),
        Instrument(TEXT("magical_medieval"), TEXT("orcs"), true) == E::KettleDrums);

    TSet<E> EnabledInstruments;
    for (const auto& Era : RegimentEraCatalog::All())
        for (const auto& Faction : Era.Factions)
            for (bool bMounted : {false, true})
                EnabledInstruments.Add(Instrument(Era.Id, Faction.Id, bMounted));
    TestEqual(TEXT("The enabled eras exercise every instrument model"), EnabledInstruments.Num(), int32(E::Count));

    TSet<FIntVector> ModelSizes;
    for (const E Model : EnabledInstruments)
    {
        const auto Figure = RegimentMusicians::Build(Model);
        TestFalse(TEXT("Every instrument has a display name"), RegimentMusicians::RoleName(Model).IsEmpty());
        TestTrue(TEXT("Every instrument has visible geometry"), Figure.Parts.Num() >= 4 && Figure.Bounds.IsValid);
        const auto Size = Figure.Bounds.GetSize();
        ModelSizes.Add(FIntVector(FMath::RoundToInt(Size.X), FMath::RoundToInt(Size.Y), FMath::RoundToInt(Size.Z)));
        for (bool bMounted : {false, true})
            TestFalse(TEXT("Carry transform stays finite"), RegimentMusicians::Carry(Model, bMounted).ContainsNaN());
    }
    TestEqual(TEXT("The models have distinct silhouettes"), ModelSizes.Num(), int32(E::Count));
    // The generic rich mount uses a shortened X axis. The proxy rider sits at the
    // same height but uses the saddle's X position.
    const auto Tack = RegimentHistoricalRiderTack(ERegimentHistoricalFigure::None);
    const auto Carry = RegimentMusicians::Carry(E::KettleDrums, true);
    const FBox UnitBounds(FVector(-.5), FVector(.5));
    const FBox RichNeck = UnitBounds.TransformBy(FTransform(FRotator(-25, 0, 0),
        FVector(55 * .72, 0, 130), FVector(28 * .72, 32, 57)));
    const FBox ProxyNeck = UnitBounds.TransformBy(FTransform(FRotator(-22, 0, 0),
        FVector(64, 0, 106), FVector(53, 35, 43)));
    const FBox RiderFrontAtSaddle(FVector(-25, -38, 98), FVector(22, 38, 148));
    for (const auto& Part : RegimentMusicians::Build(E::KettleDrums).Parts)
        for (bool bProxy : {false, true})
        {
            const FVector Feet(bProxy ? Tack.Seat.X : 0.0, 0, Tack.Seat.Z - 53.0);
            const auto Bounds = UnitBounds.TransformBy(Part.Transform.ToMatrixWithScale() *
                Carry.ToMatrixWithScale() * FTranslationMatrix(Feet));
            TestFalse(TEXT("Mounted percussion clears the horse's neck"),
                Bounds.Intersect(bProxy ? ProxyNeck : RichNeck));
            TestFalse(TEXT("Mounted percussion stays in front of the rider's legs"),
                Bounds.Intersect(RiderFrontAtSaddle));
        }

    TestTrue(TEXT("The trumpet selects a brass cue"), RegimentMusicians::Signal(E::Trumpet) == ERegimentSound::Rally);
    TestTrue(TEXT("The fife has its own cue"), RegimentMusicians::Signal(E::Fife) == ERegimentSound::FifeSignal);
    TestTrue(TEXT("The horagai has its own cue"), RegimentMusicians::Signal(E::Horagai) == ERegimentSound::ConchSignal);
    TestTrue(TEXT("The reed and fife have separate cues"), RegimentMusicians::Signal(E::Aulos) != RegimentMusicians::Signal(E::Fife));
    return !HasAnyErrors();
}
#endif
