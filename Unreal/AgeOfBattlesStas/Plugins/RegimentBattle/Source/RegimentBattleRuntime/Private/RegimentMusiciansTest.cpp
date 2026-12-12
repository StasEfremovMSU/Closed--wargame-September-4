#include "RegimentMusicians.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Math/TranslationMatrix.h"
#include "RegimentAncientFigures.h"
#include "RegimentBattleAudio.h"
#include "RegimentEraCatalog.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMusicianInstrumentTest, "RegimentBattle.Presentation.MusicianInstruments",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMusicianInstrumentTest::RunTest(const FString&)
{
    using E = ERegimentInstrument;
    using RegimentMusicians::Instrument;

    TestTrue(TEXT("Spartan foot use double reeds"), Instrument(TEXT("ancient"), TEXT("sparta"), false) == E::Aulos);
    TestTrue(TEXT("Roman foot use a cornu"), Instrument(TEXT("ancient"), TEXT("rome"), false) == E::RomanCornu);
    TestTrue(TEXT("The Egyptian trumpet has a straight body"), Instrument(TEXT("ancient"), TEXT("egypt"), false) == E::StraightTrumpet);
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
