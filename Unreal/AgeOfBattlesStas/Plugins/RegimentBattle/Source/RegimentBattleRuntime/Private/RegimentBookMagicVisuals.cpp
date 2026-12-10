#include "RegimentBookMagicVisuals.h"
#include "RegimentBookElementEffects.h"
#include "RegimentBookGraveTotemEffects.h"
#include "RegimentBookRoyalEffects.h"

namespace RegimentBookMagic
{
namespace
{
constexpr double Tau = 2. * UE_PI;

struct FGesturePath
{
    FVector Draw;
    FVector Release;
};

const FGesturePath Paths[] =
{
    {{  2,-40,122}, { 55,-26,133}}, // Point
    {{ -9,-53,113}, { 40, 13,125}}, // Sweep
    {{ 16,-34, 79}, { 14,-30,171}}, // Raise
    {{ 20,-33,150}, { 39,-31, 83}}, // Press
    {{ 10,-61,115}, { 21,-16,123}}, // Gather
    {{-22,-45,148}, { 58,-29,112}}, // Hurl
    {{  8,-16,109}, { 30,-49,144}}, // Ward
    {{ 12,-41,153}, {  6,-45, 70}}, // Lower
    {{-10,-49,140}, { 43,-25,146}}, // Trace clockwise
    {{ 12,-15,142}, { 28,-57,113}}, // Counterclockwise rewind
};
static_assert(UE_ARRAY_COUNT(Paths) == static_cast<uint8>(EGesture::UnwindDial) + 1);

FVector ForwardTo(const FVector& Source, const FVector& Target)
{
    const FVector Heading = (Target - Source).GetSafeNormal2D();
    return Heading.IsNearlyZero() ? FVector::ForwardVector : Heading;
}

// The mesh is a 100 cm sphere. Each instance tapers into one faceted stroke.
void Stroke(TArray<FTransform>& Out, const FVector& A, const FVector& B, double Diameter)
{
    const FVector Delta = B - A;
    const double Length = Delta.Size();
    if (Length < .01 || Diameter < .01)
        return;
    Out.Emplace(FQuat::FindBetweenNormals(FVector::UpVector, Delta / Length),
        (A + B) * .5, FVector(Diameter, Diameter, Length) * .01);
}
}

bool DescribeEffect(FStringView SpellId, FSpellVisual& Out)
{
    if (SpellId == TEXT("thunder_lightning"))
    {
        Out = {EGesture::Point, EShape::Arc, 70.f, 155.f, 9};
        return true;
    }
    using G = EGesture;
    using S = EShape;
    static const struct { const TCHAR* Id; FSpellVisual Visual; } TimeCards[] = {
        {TEXT("time_rift"),         {G::TraceDial,  S::Arc,       170.f, 180.f,  8}},
        {TEXT("time_loop"),         {G::UnwindDial, S::Spiral,    125.f, 115.f, 10}},
        {TEXT("time_stasis"),       {G::TraceDial,  S::Halo,      100.f, 160.f,  8}},
        {TEXT("time_ghost_arrows"), {G::TraceDial,  S::Shards,    180.f, 130.f,  6}},
        {TEXT("time_slow"),         {G::UnwindDial, S::Ring,      155.f,  30.f, 12}},
        {TEXT("time_winds"),        {G::TraceDial,  S::Disperse,  190.f, 150.f,  8}},
        {TEXT("time_return"),       {G::UnwindDial, S::Echo,      145.f, 170.f,  3}},
        {TEXT("time_corridor"),     {G::TraceDial,  S::Thread,    250.f,  85.f,  6}},
    };
    for (const auto& Card : TimeCards)
        if (SpellId == Card.Id)
        {
            Out = Card.Visual;
            return true;
        }
    return DescribeElementEffect(SpellId, Out) || DescribeRoyalEffect(SpellId, Out)
        || DescribeGraveTotemEffect(SpellId, Out);
}

FVector CastingHand(EGesture Gesture, double Progress)
{
    const FVector Rest(12., -32., 99.);
    const FGesturePath& Path = Paths[static_cast<uint8>(Gesture)];
    const double T = FMath::Clamp(Progress, 0., 1.);
    if ((Gesture == EGesture::TraceDial || Gesture == EGesture::UnwindDial) && T > .38 && T < .67)
    {
        const double Sweep = FMath::SmoothStep(.38, .67, T);
        const double Arc = FMath::Sin(UE_PI * Sweep);
        const double Direction = Gesture == EGesture::TraceDial ? 1. : -1.;
        return FMath::Lerp(Path.Draw, Path.Release, Sweep) + FVector(0., -9., 13. * Direction) * Arc;
    }
    if (T < .38)
        return FMath::Lerp(Rest, Path.Draw, FMath::SmoothStep(0., .38, T));
    if (T < .67)
        return FMath::Lerp(Path.Draw, Path.Release, FMath::SmoothStep(.38, .67, T));
    return FMath::Lerp(Path.Release, Rest, FMath::SmoothStep(.67, 1., T));
}

FVector FlightCenter(const FSpellVisual& Visual, const FVector& Source, const FVector& Target, double Progress)
{
    const double Travel = FMath::SmoothStep(.58, 1., Progress);
    const double Height = Visual.HeightCm * (.48 * Travel + .34 * FMath::Sin(UE_PI * Travel));
    return FMath::Lerp(Source, Target, Travel) + FVector::UpVector * Height;
}

void AppendWindup(TArray<FTransform>& Out, const FSpellVisual& V, const FVector& Source,
    const FVector& Target, double T)
{
    if (T <= 0. || T >= 1.)
        return;
    const FVector Forward = ForwardTo(Source, Target);
    const FVector Side = FVector::CrossProduct(FVector::UpVector, Forward);
    const double Travel = FMath::SmoothStep(.58, 1., T);
    const double Charge = FMath::SmoothStep(0., .40, T);
    const double Fade = 1. - FMath::SmoothStep(.84, 1., T);
    const double Bend = FMath::Sin(UE_PI * Travel);
    const int32 Count = FMath::Clamp<int32>(V.Count, 2, 6);
    const FVector Center = FlightCenter(V, Source, Target, T);
    // Hand seals tighten on release; ribbons then point along the flight tangent.
    for (int32 I = 0; I < Count; ++I)
    {
        const double Angle = Tau * (double(I) / Count + .48 * T);
        const FVector Spoke = Side * FMath::Cos(Angle) + FVector::UpVector * FMath::Sin(Angle);
        const double Knot = FMath::Min(28., V.RadiusCm * .20) * Charge * (1. - .82 * Travel);
        const FVector A = Center + Spoke * Knot;
        Stroke(Out, A, Center + Spoke * (.40 * Knot) + Forward * (8. + Bend * 45.),
            (3. + Charge * 3.) * Fade);
    }
    if (T > .58 && FVector::DistSquared(Source, Target) > FMath::Square(150.))
    {
        FVector Previous = Center;
        for (int32 Part = 1; Part <= 5; ++Part)
        {
            const FVector Tail = FlightCenter(V, Source, Target, FMath::Max(.58, T - .024 * Part));
            Stroke(Out, Tail, Previous, 1.8 * (6 - Part) * Fade);
            Previous = Tail;
        }
    }
}

void AppendPulse(TArray<FTransform>& Out, const FSpellVisual& V, const FVector& Source,
    const FVector& Target, double T, bool bSucceeded)
{
    if (T < 0. || T >= 1.)
        return;
    const FVector Up = FVector::UpVector;
    const FVector F = ForwardTo(Source, Target);
    const FVector S = FVector::CrossProduct(Up, F);
    const auto Radial = [&](double A) { return F * FMath::Cos(A) + S * FMath::Sin(A); };
    const double Fade = 1. - FMath::SmoothStep(.70, 1., T);
    const double Rise = FMath::SmoothStep(0., .46, T);
    const double R = V.RadiusCm;
    const double H = V.HeightCm;
    const int32 N = FMath::Clamp<int32>(V.Count, 1, 12);
    const double Width = FMath::Clamp(R * .085, 6., 23.) * Fade;
    // Local geometry is authored at the target. Stroke() consumes world coordinates.
    const auto Line = [&](FVector A, FVector B, double Thickness = 1.)
    {
        Stroke(Out, Target + A, Target + B, Width * Thickness);
    };
    if (!bSucceeded)
    {
        // Impact splits in a fan facing back toward the caster, then drops to the ground.
        const double Fall = (1. - T) * (1. + T);
        for (int32 I = 0; I < 3; ++I)
        {
            const FVector Deflection = -F * .8 + S * (.65 * (I - 1));
            const FVector Tip = Deflection * (R * (.14 + .48 * T)) + Up * (H * (.18 + .52 * Fall));
            Line(Tip, Tip - Deflection * (18. * Fade) + Up * (12. * T), .58);
        }
        return;
    }
    for (int32 I = 0; I < N; ++I)
    {
        const double U = (I + .5) / N;
        const double X = 2. * U - 1.;
        const double A = Tau * U;
        const double Step = Tau / FMath::Max(N, 3);
        const FVector D = Radial(A);
        switch (V.Shape)
        {
        case EShape::Burst:
        {
            const FVector Ray = D * R + Up * (H * (.35 + .55 * (I % 3) / 2.));
            const double Wave = .18 + .82 * Rise;
            Line(Ray * (.55 * Wave) + Up * 8., Ray * Wave + Up * 8., 1.25);
            break;
        }
        case EShape::Arc:
        {
            const auto Bow = [&](double UPos)
            {
                return S * ((2. * UPos - 1.) * R) + F * (T * .45 * R)
                    + Up * (9. + H * (.18 + .82 * FMath::Sin(UE_PI * UPos)) * (.58 + .42 * Rise));
            };
            Line(Bow(double(I) / N), Bow(double(I + 1) / N));
            break;
        }
        case EShape::Ring:
        {
            const double Radius = R * (.46 + .54 * Rise);
            const FVector Lift = Up * (H * (.24 + .21 * T));
            Line(Radial(A - .46 * Step + T) * Radius + Lift,
                Radial(A + .46 * Step + T) * Radius + Lift);
            break;
        }
        case EShape::Wall:
        {
            const FVector Foot = S * (X * R);
            const double Lick = .80 + .20 * FMath::Sin(17. * T + A);
            Line(Foot + Up * 4., Foot + Up * (H * Lick * (.21 + .79 * Rise)) + F * (18. * Lick), 1.65);
            break;
        }
        case EShape::Spiral:
        {
            const auto Coil = [&](double Pos)
            {
                return Radial(Tau * (1.65 * Pos + T)) * (R * (.14 + .82 * Pos))
                    + Up * (5. + H * Pos * (.50 + .50 * Rise));
            };
            Line(Coil(double(I) / N), Coil(double(I + 1) / N), 1.16);
            break;
        }
        case EShape::Ground:
        {
            const double Branch = R * (.24 + .76 * Rise);
            const FVector Root = D * (.16 * Branch) + Up * 3.;
            const FVector Fork = Radial(A + .24) * (.58 * Branch) + Up * (H * .15 + 3.);
            Line(Root, Fork);
            Line(Fork, D * Branch + Up * 4., .60);
            break;
        }
        case EShape::Column:
        {
            const FVector Foot = D * (.23 * R);
            const double Flicker = .82 + .18 * FMath::Cos(A + 13. * T);
            Line(Foot, Foot * .38 + Up * (H * Flicker * (.24 + .76 * Rise)), 2.1);
            break;
        }
        case EShape::Veil:
        {
            const FVector Foot = S * (X * R) + F * (X * X * R * .25);
            const FVector Shoulder = Foot + F * (.20 * R) + Up * (H * (.35 + .25 * Rise));
            Line(Foot + Up * 4., Shoulder, .75);
            Line(Shoulder, Foot + S * (.16 * R) + Up * (H * (.70 + .30 * Rise)), .55);
            break;
        }
        case EShape::Shards:
        {
            const FVector Drift = Radial(A + .65 * T);
            const double Level = .15 + .72 * ((I * 5 + 2) % 7) / 6.;
            const FVector Mid = Drift * (R * (.33 + .67 * T)) + Up * (H * Level);
            Line(Mid, Mid + Drift * (R * .23) + Up * (H * (.18 - .44 * T)), 1.4);
            break;
        }
        case EShape::Thread:
        {
            const auto Strand = [&](double Pos)
            {
                return F * ((2. * Pos - 1.) * R) + S * (R * .23 * FMath::Sin(Tau * (Pos - T)))
                    + Up * (H * (.45 + .22 * FMath::Cos(Tau * (Pos - T))));
            };
            Line(Strand(double(I) / N), Strand(double(I + 1) / N), .66);
            break;
        }
        case EShape::Glyph:
        {
            const double Turn = .35 * T;
            const double Radius = R * (.60 + .40 * Rise);
            const FVector Lift = Up * (H * .54);
            const auto Sigil = [&](double Angle) { return S * FMath::Cos(Angle) + Up * FMath::Sin(Angle); };
            Line(Lift + Sigil(A + Turn) * (.42 * Radius), Lift + Sigil(A + Turn) * Radius);
            Line(Lift + Sigil(A + Turn) * Radius, Lift + Sigil(A + Turn + .40 * Step) * (.83 * Radius), .65);
            break;
        }
        case EShape::Crest:
        {
            const FVector Foot = S * (X * R * .36) + Up * (H * .18);
            const FVector Rim = S * (X * R) + Up * (H * (.52 + .24 * Rise));
            Line(Foot, Rim, 1.15);
            Line(Rim, Rim + S * (.12 * R) + Up * (H * (.1 + .2 * FMath::Abs(X))), .72);
            break;
        }
        case EShape::Halo:
        {
            const double Tilt = A + .60 * T;
            const auto Crown = [&](double Angle)
            {
                return Radial(Angle) * (R * .72) + Up * (H * (.75 + .11 * FMath::Cos(Angle) + .13 * Rise));
            };
            Line(Crown(Tilt - Step * .44), Crown(Tilt + Step * .44), .70);
            Line(Crown(Tilt), Crown(Tilt) + Up * (.15 * H * Fade), .45);
            break;
        }
        case EShape::Disperse:
        {
            const FVector Ash = Radial(A + T) * (R * (.15 + T)) + Up * (H * (.18 + U * T));
            Line(Ash, Ash + Radial(A + T + 1.) * (R * .19 * Fade) + Up * (H * .17 * Fade), .73);
            break;
        }
        case EShape::Shockwave:
        {
            const double Radius = R * (.10 + .90 * T);
            const FVector Front = D * Radius + Up * (5. + H * (.35 * (1. - T)));
            Line(Radial(A - Step * .47) * Radius + Up * 3., Front, 1.12);
            Line(Front, Radial(A + Step * .47) * Radius + Up * 3., 1.12);
            break;
        }
        case EShape::Echo:
        {
            const FVector Offset = -F * (U * R * (.35 + .65 * T));
            const double Level = H * (1. - .42 * U);
            const FVector Heel = Offset - S * (Level * .13) + Up * 5.;
            const FVector Chest = Offset + Up * (.67 * Level);
            Line(Heel, Chest, .80);
            Line(Chest, Offset + F * (.22 * Level) + Up * Level, .95);
            break;
        }
        }
    }
}
}
