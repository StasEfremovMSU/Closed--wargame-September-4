#include "RegimentMagicEffects.h"

namespace RegimentMagicEffects
{
namespace
{
using battle::SpellKind;
using RegimentBookMagic::EGesture;
using RegimentBookMagic::EShape;
using RegimentBookMagic::FSpellVisual;

enum class EImpactPattern : uint8 { Burst, Fan, Ring, Line, Fountain, Inward };

struct FImpactStyle
{
    EImpactPattern Pattern;
    double Spread;
    double Lift;
    double Turns;
};

// Each first beat echoes the existing book silhouette at a much finer scale.
constexpr FImpactStyle ImpactStyles[] =
{
    {EImpactPattern::Burst,    .82,  .55,  .18}, // Burst
    {EImpactPattern::Fan,      .70,  .82,  .10}, // Arc
    {EImpactPattern::Ring,     .96,  .18,  .38}, // Ring
    {EImpactPattern::Line,     .83, 1.11,  .12}, // Wall
    {EImpactPattern::Fountain, .60, 1.55,  .98}, // Spiral
    {EImpactPattern::Inward,   .90,  .44,  .19}, // Ground
    {EImpactPattern::Fountain, .52, 1.93,  .58}, // Column
    {EImpactPattern::Line,     .72,  .76, -.22}, // Veil
    {EImpactPattern::Burst,   1.03, 1.04, -.12}, // Shards
    {EImpactPattern::Fan,      .57,  .46,  .34}, // Thread
    {EImpactPattern::Inward,   .66,  .71, -.40}, // Glyph
    {EImpactPattern::Fan,      .88, 1.31, -.16}, // Crest
    {EImpactPattern::Ring,     .58,  .83, -.57}, // Halo
    {EImpactPattern::Burst,   1.06,  .73,  .43}, // Disperse
    {EImpactPattern::Ring,    1.12,  .29,  .10}, // Shockwave
    {EImpactPattern::Inward,   .77, 1.02, -.74}, // Echo
};
static_assert(UE_ARRAY_COUNT(ImpactStyles) == static_cast<int32>(EShape::Echo) + 1);

FSpellVisual DetailProfile(SpellKind Spell)
{
    if (const auto* Visual = BookVisual(Spell))
        return *Visual;
    switch (Spell)
    {
    case SpellKind::FireBolt:   return {EGesture::Hurl,   EShape::Burst,     97.f, 128.f,  9};
    case SpellKind::GraveRaise: return {EGesture::Raise,  EShape::Spiral,   115.f, 114.f,  8};
    case SpellKind::GraveGloom: return {EGesture::Lower,  EShape::Veil,     185.f, 130.f,  9};
    case SpellKind::GraveSurge: return {EGesture::Sweep,  EShape::Ground,   164.f, 112.f,  9};
    case SpellKind::Dread:      return {EGesture::Press,  EShape::Crest,    140.f, 142.f,  7};
    case SpellKind::Wither:     return {EGesture::Gather, EShape::Disperse, 106.f,  88.f,  8};
    case SpellKind::Ward:       return {EGesture::Ward,   EShape::Halo,     118.f, 155.f,  8};
    case SpellKind::Mend:       return {EGesture::Raise,  EShape::Glyph,    106.f,  98.f,  6};
    default:                   return {EGesture::Point,  EShape::Burst,   120.f, 104.f,  8};
    }
}

FVector DetailForward(const FVector& Source, const FVector& Target)
{
    return (Target - Source).GetSafeNormal2D(UE_DOUBLE_SMALL_NUMBER, FVector::ForwardVector);
}

void DetailStroke(TArray<FTransform>& Out, const FVector& A, const FVector& B, double Diameter)
{
    if (Out.Num() >= MaxDetailInstancesPerPalette || Diameter < .12)
        return;
    const FVector Offset = B - A;
    const double Length = Offset.Size();
    if (Length >= .12)
        Out.Emplace(FQuat::FindBetweenNormals(FVector::UpVector, Offset / Length),
            (A + B) * .5, FVector(Diameter, Diameter, Length) * .01);
}

void AppendDemonDetail(TArray<FTransform>& Out, const FVector& Chest, const FVector& Forward, double T)
{
    const FVector Up = FVector::UpVector;
    const FVector Side = FVector::CrossProduct(Up, Forward);
    if (T < .46)
    {
        const FVector Portal = Chest - Forward * 225. + Up * 365.;
        const double Radius = FMath::Lerp(94., 52., T / .46);
        const double Fade = 1. - FMath::SmoothStep(.33, .46, T);
        for (int32 I = 0; I < 12; ++I)
        {
            const double Angle = I * UE_TWO_PI / 12. + T * 10.;
            const FVector Rim = Side * FMath::Cos(Angle) + Up * FMath::Sin(Angle);
            const FVector Tangent = -Side * FMath::Sin(Angle) + Up * FMath::Cos(Angle);
            const FVector A = Portal + Radius * Rim;
            DetailStroke(Out, A, A + Tangent * (10. + 6. * (I % 3)) + Forward * 20., 4.5 * Fade);
        }
    }
    if (T < DemonContact - .035 || T > .97)
        return;
    const double Sweep = FMath::SmoothStep(DemonContact - .035, DemonContact + .085, T);
    const double Fade = 1. - FMath::SmoothStep(DemonContact + .055, .97, T);
    // Three staggered cuts share the victim's chest anchor. The cuts rake down and across as the demon exits.
    for (int32 I = 0; I < 3; ++I)
    {
        const FVector Start = Chest - Forward * (40. - 38. * Sweep) + Side * ((I - 1.) * 20. - 24.)
            + Up * (39. - 14. * Sweep);
        const FVector Middle = Chest + Forward * (1. + 31. * Sweep) + Side * ((I - 1.) * 20.)
            - Up * (4. + 18. * Sweep);
        const FVector End = Middle + Forward * 42. + Side * 23. - Up * 25.;
        DetailStroke(Out, Start, Middle, (8. + (I == 1) * 3.) * Fade);
        DetailStroke(Out, Middle, End, 4.2 * Fade);
    }
    for (int32 I = 0; I < 7; ++I)
    {
        const double Angle = I * UE_TWO_PI / 7.;
        const FVector Ray = Forward * FMath::Cos(Angle) + Side * FMath::Sin(Angle);
        const FVector A = Chest + Ray * (9. + 64. * Sweep) + Up * (5. + 42. * Sweep);
        DetailStroke(Out, A, A + Ray * 16. + Up * 22., 4.6 * Fade);
    }
}
}

void AppendDetailWindup(TArray<FTransform>& Out, SpellKind Spell, const FVector& Hand,
    const FVector& Target, double T)
{
    if (!(T > 0. && T < 1.) || Out.Num() >= MaxDetailInstancesPerPalette)
        return;
    const auto V = DetailProfile(Spell);
    const auto& Style = ImpactStyles[static_cast<int32>(V.Shape)];
    const FVector Up = FVector::UpVector;
    const FVector Forward = DetailForward(Hand, Target);
    const FVector Side = FVector::CrossProduct(Up, Forward);
    const double Release = Spell == SpellKind::FireBolt ? FireRelease : Spell == SpellKind::GraveRaise ? .30 : .58;
    const double Charge = FMath::SmoothStep(.05, .34, T);
    const double Fade = Charge * (1. - FMath::SmoothStep(.91, 1., T));
    const double Spin = 5. + Style.Turns * 2. + static_cast<uint8>(V.Gesture) * .34;
    const double Radius = FMath::Clamp(V.RadiusCm * .19, 20., 51.);
    const bool bFlight = T > Release && FVector::DistSquared(Hand, Target) > FMath::Square(90.);
    if (!bFlight)
    {
        // Opposed curls gather around the presented hand; their radius tightens through release.
        const double Knot = Radius * (1.30 - .80 * FMath::SmoothStep(.33, .96, T));
        for (const double Direction : {-1., 1.})
        {
            const auto Curl = [&](double U)
            {
                const double Angle = Direction * (T * Spin + U * 3.6);
                const double R = Knot * (1. - .68 * U);
                return Hand + (Side * FMath::Cos(Angle) + Up * FMath::Sin(Angle)) * R
                    + Forward * (Direction * (1. - U) * 16.);
            };
            for (int32 I = 0; I < 6; ++I)
                DetailStroke(Out, Curl(I / 6.), Curl((I + .67) / 6.), (2.4 + (I % 3) * .7) * Fade);
        }
        return;
    }

    const auto Flight = [&](double Time)
    {
        if (Spell == SpellKind::FireBolt)
        {
            const double U = FMath::Clamp((Time - FireRelease) / (1. - FireRelease), 0., 1.);
            return FMath::Lerp(Hand, Target + Up * 108., U) + Up * (152. * FMath::Sin(U * UE_PI));
        }
        if (Spell == SpellKind::GraveRaise)
        {
            const double U = FMath::SmoothStep(.30, .88, Time);
            return FMath::Lerp(Hand, Target + Up * 44., U) + Up * (55. * FMath::Sin(U * UE_PI));
        }
        return RegimentBookMagic::FlightCenter(V, Hand, Target, Time);
    };
    const double Stretch = FMath::Clamp(650. / FVector::Dist(Hand, Target), .13, 1.);
    const double Travel = (T - Release) / (1. - Release);
    const double Coil = Radius * (1.09 - .89 * FMath::SmoothStep(.60, 1., Travel));
    for (const double Direction : {-1., 1.})
    {
        const auto Ribbon = [&](double U)
        {
            const double Delayed = FMath::Max(Release, T - U * Stretch * .19);
            const double Angle = Direction * (T * Spin - U * 5.4) + (Direction < 0. ? UE_PI : 0.);
            return Flight(Delayed) + Coil * (Side * FMath::Cos(Angle) + Up * FMath::Sin(Angle)) * (1. - .55 * U);
        };
        for (int32 I = 0; I < 7; ++I)
            DetailStroke(Out, Ribbon(I / 7.), Ribbon((I + .74) / 7.), (7.2 - I * .73) * Fade);
    }
}

void AppendDetailPulse(TArray<FTransform>& Out, SpellKind Spell, const FVector& Source,
    const FVector& Target, double T, bool bSucceeded)
{
    if (!(T >= 0. && T < 1.) || Out.Num() >= MaxDetailInstancesPerPalette)
        return;
    const auto V = DetailProfile(Spell);
    const auto& Style = ImpactStyles[static_cast<int32>(V.Shape)];
    const FVector Up = FVector::UpVector;
    const FVector Forward = DetailForward(Source, Target);
    const FVector Side = FVector::CrossProduct(Up, Forward);
    const double Radius = FMath::Clamp(V.RadiusCm * .65, 53., 245.);
    const double Height = FMath::Clamp(V.HeightCm * .82, 40., 230.);
    FVector Center = Target + Up * 16.;
    if (Spell == SpellKind::FireBolt || Spell == SpellKind::BookGraveWingedDemon)
        Center = Target + Up * (Spell == SpellKind::FireBolt ? 108. : 90.);
    else if (Spell == SpellKind::GraveRaise)
        Center = FMath::Lerp(Source, Target, bSucceeded ? FMath::SmoothStep(.03, .48, T) : 0.) +
            Up * (bSucceeded ? 44. + 59. * FMath::SmoothStep(.26, .85, T) : 44. - 34. * T);

    if (!bSucceeded)
    {
        for (int32 I = 0; I < 3; ++I)
        {
            const FVector Deflect = -Forward + Side * ((I - 1.) * .62);
            const FVector A = Center + Deflect * (10. + 55. * T) + Up * (18. * (1. - T));
            DetailStroke(Out, A, A + Deflect * 16. + Up * (8. - 14. * T), 3.8 * (1. - .9 * T));
        }
        return;
    }
    if (Spell == SpellKind::BookGraveWingedDemon)
    {
        AppendDemonDetail(Out, Center, Forward, T);
        return;
    }

    const double Collision = FMath::SmoothStep(0., .19, T);
    const double Outward = FMath::SmoothStep(.12, .84, T);
    const double Fade = 1. - FMath::SmoothStep(.50, 1., T);
    const auto RayAt = [&](double Angle) { return Forward * FMath::Cos(Angle) + Side * FMath::Sin(Angle); };
    // The incoming streams pinch to one collision before the secondary silhouette opens.
    const double PinchFade = 1. - FMath::SmoothStep(.15, .41, T);
    for (const double Direction : {-1., 1.})
        for (int32 I = 0; I < 4; ++I)
        {
            const double U = (I + .5) / 4.;
            const double Angle = Direction * (U * 2.4 + T * 9.) + (Direction < 0. ? UE_PI : 0.);
            const FVector Ray = RayAt(Angle);
            const FVector A = Center + Ray * (Radius * U * (1. - .92 * Collision)) + Up * (U * Height * .28);
            DetailStroke(Out, A, A - Ray * (11. + 12. * U) + Up * (6. + 10. * Collision), 4.6 * PinchFade);
        }

    const double Glint = 1. - FMath::SmoothStep(.13, .33, T);
    for (int32 I = 0; I < 4; ++I)
    {
        const FVector Ray = RayAt(I * .25 * UE_TWO_PI + Style.Turns * T);
        const FVector A = Center + Ray * (3. + Collision * 20.) + Up * (12. + 11. * Collision);
        DetailStroke(Out, A, A + (Ray + Up * .8) * (19. + 16. * Collision), (8. + 4. * Collision) * Glint);
    }

    for (int32 I = 0; I < 12; ++I)
    {
        const double U = (I + .5) / 12.;
        const double X = 2. * U - 1.;
        const double Angle = UE_TWO_PI * (U + Style.Turns * T);
        FVector Ray = RayAt(Angle);
        const double Spread = Radius * Style.Spread;
        const double Peak = Height * Style.Lift;
        double Distance = Spread * (.15 + Outward);
        double Z = Peak * (.17 + .83 * FMath::Sin(UE_PI * (.13 + .75 * T))) * (.45 + .55 * (I % 5) / 4.);
        switch (Style.Pattern)
        {
        case EImpactPattern::Burst:
            Distance *= .72 + .28 * (I % 3);
            break;
        case EImpactPattern::Fan:
            Ray = RayAt(X * 1.10 + Style.Turns * T);
            Z *= 1. - .55 * FMath::Abs(X);
            break;
        case EImpactPattern::Ring:
            Z *= .79 + .21 * (I % 2);
            break;
        case EImpactPattern::Line:
            Ray = Side * X + Forward * (I % 2 ? .18 : -.18);
            Distance *= .55 + .45 * U;
            break;
        case EImpactPattern::Fountain:
            Distance *= (.15 + U * .96) * (.8 + .35 * Outward);
            Z = Peak * (.25 + .75 * U) * (.15 + .85 * FMath::SmoothStep(.02, .38, T));
            break;
        case EImpactPattern::Inward:
            Distance = Spread * (1.02 - .70 * Outward);
            Ray = RayAt(-Angle);
            break;
        }
        const FVector A = Center + Ray * Distance + Up * Z;
        const FVector Tangent = FVector::CrossProduct(Up, Ray);
        const double Length = (13. + 5. * (I % 4)) * (.56 + .44 * Fade);
        DetailStroke(Out, A, A + (Ray * .61 + Tangent * Style.Turns + Up * (.35 + Style.Lift * .46)) * Length,
            (4.4 + (I % 3) * 1.6) * Fade);
    }
}
}
