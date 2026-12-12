#include "RegimentMagicRingEffects.h"

#include "Math/RotationMatrix.h"
#include "RegimentBattlePlayback.h"

#include <algorithm>

namespace RegimentMagicRing
{
namespace
{
constexpr int32 Segments = 24;
constexpr int32 MotesPerStrand = 4;
constexpr double CoilEnd = .19;
constexpr double FirstWeave = 2. / 3.;
constexpr double SecondWeave = 5. / 6.;

static_assert(StrandCount * (Segments * 2 + MotesPerStrand) <= InstanceBudget);
static_assert(StrandCount * (Segments + MotesPerStrand) + 4 <= InstanceBudget);

double Smooth(double Value)
{
    const double T = FMath::Clamp(Value, 0., 1.);
    return T * T * (3. - 2. * T);
}

FVector StrandPoint(const FRegimentMagicRingCue& Cue, int32 Mage, double U, double Turn, double Lift, const FVector& Gust)
{
    const FVector Hand = Cue.Anchors[Mage];
    const double Azimuth = 2. * UE_PI * Mage / StrandCount;
    const double CoilAngle = Azimuth + (2.4 * Smooth(U / .16) + 2. * U) * UE_PI - Turn * Smooth(U / .25);
    const double Join = Smooth((U - CoilEnd) / (FirstWeave - CoilEnd));
    const double CoilRadius = FMath::Lerp(23., 58., Smooth(U / .25)) * (1. - Join);
    const double BraidRadius = 95. * Smooth((U - .48) / .16) * FMath::Sin((U - FirstWeave) * 6. * UE_PI);
    const double BraidAngle = Azimuth + (U - FirstWeave) * 3. * UE_PI - Turn;
    const FVector Coil(FMath::Cos(CoilAngle) * CoilRadius, FMath::Sin(CoilAngle) * CoilRadius, 0.);
    const FVector Braid(FMath::Cos(BraidAngle) * BraidRadius, FMath::Sin(BraidAngle) * BraidRadius, 0.);
    const FVector Drift = Gust * Smooth((U - .36) / .64);
    const FVector Axis(Cue.Center.X, Cue.Center.Y, Cue.Center.Z + 115.);
    // Keep the hand coils low, then ease the extra height into the climb.
    const double Climb = FMath::Max(0., U - CoilEnd);
    double Height = 710. * U * FMath::Lerp(.48, 1., Smooth(U / .65)) +
        1620. * Climb * Smooth(Climb / .35);
    FVector Crown = Braid;
    if (Cue.bGrave)
    {
        const double Rise = Smooth((U - .35) / .58);
        const double Twist = Azimuth + 13. * U - Turn + .35 * FMath::Sin(Turn * 2. + Azimuth);
        const double Radius = Rise * (205. + 95. * FMath::Sin(U * 11. - Turn + Azimuth));
        Crown += FVector(FMath::Cos(Twist), FMath::Sin(Twist), 0.) * Radius;
        Height += 2600. * FMath::Max(0., (U - .24) / .76) * Rise;
    }
    return FMath::Lerp(Hand, Axis, Join) + Coil + Crown + Drift + FVector::UpVector * (Height + Lift);
}
}

TStaticArray<int32, StrandCount> HumanColorBatches(const TStaticArray<battle::MagicSchool, StrandCount>& Schools)
{
    using School = battle::MagicSchool;
    constexpr School Palette[] = {School::Fire, School::Nature, School::Air, School::Water, School::Illusion};
    static_assert(UE_ARRAY_COUNT(Palette) == StrandCount);
    TStaticArray<int32, StrandCount> Batches;
    bool Used[StrandCount] = {};
    for (int32 Mage = 0; Mage < StrandCount; ++Mage)
    {
        Batches[Mage] = INDEX_NONE;
        for (int32 Color = 0; Color < StrandCount; ++Color)
            if (Schools[Mage] == Palette[Color] && !Used[Color])
            {
                Used[Color] = true;
                Batches[Mage] = Color;
                break;
            }
    }

    int32 Available = 0;
    for (int32& Batch : Batches)
        if (Batch == INDEX_NONE)
        {
            while (Used[Available])
                ++Available;
            Batch = Available++;
        }
    return Batches;
}

TArray<FRegimentMagicRingCue> CollectWindups(const battle::World& World,
    TFunctionRef<FVector(const battle::Vec3&)> GroundAt)
{
    TArray<FRegimentMagicRingCue> Windups;
    if (World.outcome != battle::BattleOutcome::Running)
        return Windups;

    using School = battle::MagicSchool;
    for (const auto& Cast : World.magic_casts)
    {
        if (Cast.due_tick <= World.tick)
            continue;
        const auto* Caster = battle::FindUnit(World, Cast.caster);
        if (!Caster || !Caster->alive)
            continue;
        auto Roster = battle::MagicCircleRoster(World, Cast.caster);
        if (Roster.size() < StrandCount)
            continue;
        const auto Leader = std::ranges::find(Roster, Cast.caster);
        if (Leader == Roster.end())
            continue;
        std::rotate(Roster.begin(), Leader, Leader + 1);

        const auto CasterOfficer = std::ranges::find(World.officers, Cast.caster, &battle::OfficerSpec::unit);
        if (CasterOfficer == World.officers.end())
            continue;
        FRegimentMagicRingCue Cue;
        Cue.bGrave = CasterOfficer->magic_school == School::Grave;
        const auto* Book = battle::FindBookSpell(Cast.spell);

        Cue.bActive = true;
        Cue.Caster = Cast.caster;
        Cue.DueTick = Cast.due_tick;
        Cue.bAutomatic = Cast.automatic;
        TStaticArray<School, StrandCount> Schools;
        FVector Center = FVector::ZeroVector;
        int32 NearbyMembers = 0;
        for (int32 Index = 0; Index < StrandCount; ++Index)
        {
            const auto Id = Roster[Index];
            const auto* Member = battle::FindUnit(World, Id);
            const auto Officer = std::ranges::find(World.officers, Id, &battle::OfficerSpec::unit);
            Schools[Index] = Officer->magic_school;
            const bool bNearby = Member->alive && battle::Distance(Member->pose.position, Caster->pose.position) <= 14.f;
            const auto& Anchor = bNearby ? *Member : *Caster;
            const FVector Ground = GroundAt(Anchor.pose.position);
            const FQuat Facing(FVector::UpVector, Anchor.pose.yaw);
            if (bNearby)
            {
                Center += Ground;
                ++NearbyMembers;
                Cue.Anchors[Index] = Ground + Facing.RotateVector(FVector(18., -26., 108.));
            }
            else
            {
                // A school spell can still go ahead after the Ring of Power scatters.
                const double Angle = 2. * UE_PI * Index / StrandCount;
                Cue.Anchors[Index] = Ground + Facing.RotateVector(
                    FVector(18. + 24. * FMath::Cos(Angle), -26. + 24. * FMath::Sin(Angle), 108.));
            }
        }
        if (Cue.bGrave && Book && Book->circle_only && NearbyMembers != StrandCount)
            continue;
        Cue.Center = Center / NearbyMembers;
        if (!Cue.bGrave)
            Cue.SchoolBatches = HumanColorBatches(Schools);
        Windups.Add(MoveTemp(Cue));
    }
    return Windups;
}

void UpdateCues(TArray<FRegimentMagicRingCue>& Cues, TArray<FRegimentMagicRingCue> Windups,
    std::span<const battle::BattleEvent> Events)
{
    Cues.RemoveAll([&](FRegimentMagicRingCue& Cue)
    {
        if (Cue.bReleased)
            return false;
        for (const auto& Event : Events)
            if (Event.kind == battle::EventKind::SpellResolved && Event.source == Cue.Caster && Event.due_tick == Cue.DueTick)
            {
                if (Event.reason == "spell cancelled")
                    return true;
                Cue.bReleased = true;
                Cue.Phase = 0.f;
                return false;
            }
        return true;
    });
    Cues.Append(MoveTemp(Windups));
}

void SamplePhases(TArray<FRegimentMagicRingCue>& Cues, uint64 Tick, double Fraction)
{
    Cues.RemoveAll([&](FRegimentMagicRingCue& Cue)
    {
        Cue.Phase = EffectPhase(Cue, Tick, Fraction);
        return Cue.bReleased && Cue.Phase >= float(ReleaseSeconds);
    });
}

FRegimentMagicRingCue SelectFeedbackCue(TConstArrayView<FRegimentMagicRingCue> Cues, const FRegimentMagicRingCue& Previous)
{
    const auto Releasing = [](const FRegimentMagicRingCue& Cue) { return Cue.bReleased && Cue.Phase >= 0.f; };
    const FRegimentMagicRingCue* Best = nullptr;
    for (const auto& Cue : Cues)
    {
        if (Releasing(Cue) && Releasing(Previous) && Cue.Caster == Previous.Caster && Cue.DueTick == Previous.DueTick)
            return Cue;
        if (!Best || (Releasing(Cue) && !Releasing(*Best)) ||
            (Releasing(Cue) == Releasing(*Best) && Best->bAutomatic && !Cue.bAutomatic))
            Best = &Cue;
    }
    return Best ? *Best : FRegimentMagicRingCue{};
}

FLinearColor BatchColor(int32 Batch)
{
    static const FColor Colors[] = {
        {255, 91, 24}, {84, 214, 64}, {218, 234, 246}, {53, 134, 255}, {228, 86, 229},
        {18, 19, 23}, {94, 97, 107}, {255, 242, 205}, {111, 106, 119}
    };
    static_assert(UE_ARRAY_COUNT(Colors) == BatchCount);
    return FLinearColor::FromSRGBColor(Colors[Batch]);
}

float EffectPhase(const FRegimentMagicRingCue& Cue, uint64 Tick, double Fraction)
{
    const double SinceDue = double(Tick) - double(Cue.DueTick) + FMath::Max(Fraction, 0.);
    if (Cue.bReleased)
    {
        const double WindupTail = battle::MagicWindupTicks * (RegimentMagicEffects::AnimationTimeScale - 1.);
        return float(FMath::Clamp(SinceDue - WindupTail, -WindupTail,
            ReleaseSeconds / FRegimentBattlePlayback::StepSeconds) * FRegimentBattlePlayback::StepSeconds);
    }
    return float(RegimentMagicEffects::WindupPhase(SinceDue));
}

double GrowthPhase(const FRegimentMagicRingCue& Cue)
{
    if (!Cue.bReleased)
        return Cue.Phase;
    const double WindupSeconds = FRegimentBattlePlayback::StepSeconds * battle::MagicWindupTicks *
        RegimentMagicEffects::AnimationTimeScale;
    return FMath::Clamp(1. + Cue.Phase / WindupSeconds, 0., 1.);
}

void Append(TArray<FTransform>* Batches, const FRegimentMagicRingCue& Cue)
{
    if (!Cue.bActive || (Cue.bReleased && Cue.Phase >= float(ReleaseSeconds)))
        return;

    const double Release = Cue.bReleased ? FMath::Max(0., double(Cue.Phase)) / ReleaseSeconds : 0.;
    const double Growth = GrowthPhase(Cue);
    const double Lift = 62. * Release;
    const double Fade = 1. - Smooth(Release);
    const double Clock = Growth + Release;
    const double Turn = 2.4 * Clock;
    // The gust bends the free end of each stream while the hand coils remain anchored.
    const double Turbulence = 16. * (Clock - .92);
    const FVector Gust(210. + 215. * FMath::Sin(Turbulence), 100. * FMath::Cos(Turbulence * .61), 0.);
    const double Extent = FMath::Lerp(.13, 1., Smooth(Growth));
    const double Tail = .27 * Smooth(Release);
    for (int32 Mage = 0; Mage < StrandCount; ++Mage)
    {
        const int32 Batch = Cue.bGrave ? DarkBatch : Cue.SchoolBatches[Mage];
        FVector From = StrandPoint(Cue, Mage, Tail, Turn, Lift, Gust);
        for (int32 Part = 1; Part <= Segments; ++Part)
        {
            const double Sample = double(Part) / Segments;
            const double U = FMath::Lerp(Tail, Extent, Sample * (.45 + .55 * Sample));
            const FVector To = StrandPoint(Cue, Mage, U, Turn, Lift, Gust);
            const FVector Direction = To - From;
            const FVector Tangent = Direction.GetSafeNormal();
            const FVector Broadside(-Tangent.Y, Tangent.X, .22);
            const FQuat Rotation = FRotationMatrix::MakeFromXY(Tangent, Broadside).ToQuat();
            double Width = Fade * FMath::Lerp(28., 82., Smooth(U / CoilEnd)) *
                FMath::Lerp(1., .36, Smooth((U - .81) / .19));
            if (Cue.bGrave)
                Width *= FMath::Lerp(1., 1.75 + .36 * FMath::Sin(19. * U + Mage - Turn), Smooth((U - .25) / .47));
            const FVector Middle = (From + To) * .5;
            // Keep the short coil links from piling up and overlap the beveled ends higher in the braid.
            const double OverlapLimit = FMath::Lerp(8., 24., Smooth((U - CoilEnd) / .30));
            const double Length = Direction.Size() + FMath::Min(Width * .32, OverlapLimit);
            Batches[Batch].Emplace(Rotation, Middle, FVector(Length / 85., Width / 76., Width * .28 / 100.));
            if (Cue.bGrave)
            {
                const FVector Edge = Middle + Rotation.GetAxisY() * (.48 * Width);
                Batches[EdgeBatch].Emplace(Rotation, Edge, FVector(Length / 85., Width * .17 / 76., Width * .17 / 100.));
            }
            From = To;
        }
        for (int32 Flake = 0; Flake < MotesPerStrand; ++Flake)
        {
            const double U = FMath::Lerp(Tail, Extent, (.21 + .23 * Flake) + .055 * FMath::Sin(Clock * 8. + Mage));
            const double Angle = Turn * 2. + Flake * 2.3 + Mage * 1.9;
            const double Orbit = 54. + 37. * Flake;
            const FVector Drift = FVector(Orbit * FMath::Cos(Angle), Orbit * FMath::Sin(Angle), 24. + 45. * Release) +
                Gust * U * (.07 + .05 * Flake);
            const FVector Point = StrandPoint(Cue, Mage, U, Turn, Lift, Gust) + Drift;
            const double Flicker = .91 + .12 * FMath::Cos(Angle * 1.8);
            const FVector Scale = Flake % 2 == 0 ? FVector(.105, .129, .24) : FVector(.072, .082, .32);
            Batches[AshBatch].Emplace(FRotator(19. + Gust.X * .15, FMath::RadiansToDegrees(Angle), 12.).Quaternion(),
                Point, Scale * Fade * Flicker);
        }
    }

    if (!Cue.bGrave)
        for (const double Weave : {FirstWeave, SecondWeave})
        {
            if (Extent < Weave)
                continue;
            const double Pulse = .55 + .45 * FMath::Square(FMath::Cos((Growth + Release) * 8. + Weave * 11.));
            const FVector Crossing = StrandPoint(Cue, 0, Weave, Turn, Lift, Gust);
            const FQuat Tilt(FVector::ForwardVector, .28 + .2 * FMath::Sin(Turn));
            Batches[AccentBatch].Emplace(Tilt, Crossing, FVector(.27, .27, 1.65) * Fade * Pulse);
            const FQuat Crossbar(FVector::UpVector, Turn + Weave);
            Batches[AccentBatch].Emplace(Crossbar, Crossing, FVector(1.35, .24, .24) * Fade * Pulse);
        }
}
}
