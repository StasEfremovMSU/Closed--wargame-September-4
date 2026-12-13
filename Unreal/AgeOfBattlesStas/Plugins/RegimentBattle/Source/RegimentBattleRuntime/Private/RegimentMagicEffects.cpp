#include "RegimentMagicEffects.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Magic.h"
THIRD_PARTY_INCLUDES_END

namespace
{
using battle::SpellKind;

constexpr int32 DetailPalettes[] = {0, 1, 2, 4, 5, 6, 7, 8, 9, RegimentMagicEffects::TimeBatch};
static_assert(UE_ARRAY_COUNT(DetailPalettes) == RegimentMagicEffects::DetailPaletteCount);

FVector Radial(double Angle)
{
    return FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.);
}

// A stretched sphere joins the two points. Width is the full transverse diameter in cm.
void Stroke(TArray<FTransform>& Out, const FVector& From, const FVector& To, double Width)
{
    const FVector Delta = To - From;
    const double Length = Delta.Size();
    if (Length <= UE_SMALL_NUMBER || Width <= UE_SMALL_NUMBER)
        return;
    Out.Emplace(FQuat::FindBetweenNormals(FVector::UpVector, Delta / Length), (From + To) * .5,
        FVector(Width, Width, Length) * .01);
}
}

namespace RegimentMagicEffects
{
const RegimentBookMagic::FSpellVisual* BookVisual(SpellKind Spell)
{
    using namespace RegimentBookMagic;
    static const auto Profiles = []
    {
        std::array<TOptional<FSpellVisual>, size_t(SpellKind::Count)> Result{};
        for (const auto& Card : battle::AllBookSpells())
        {
            if (Card.spell == SpellKind::FireBolt || Card.spell == SpellKind::GraveRaise)
                continue;
            FSpellVisual Profile{};
            if (DescribeEffect(FStringView(UTF8_TO_TCHAR(Card.id.data())), Profile))
                Result[size_t(Card.spell)] = Profile;
        }
        Result[size_t(SpellKind::FireRing)] = FSpellVisual{EGesture::Sweep, EShape::Ring, 285.f, 95.f, 10};
        Result[size_t(SpellKind::FireEdge)] = FSpellVisual{EGesture::Gather, EShape::Crest, 205.f, 145.f, 5};
        return Result;
    }();
    return size_t(Spell) < Profiles.size() && Profiles[size_t(Spell)].IsSet()
        ? &Profiles[size_t(Spell)].GetValue() : nullptr;
}

int32 BatchIndex(SpellKind Spell)
{
    if (const auto* Book = battle::FindBookSpell(Spell))
    {
        switch (Book->spec.school)
        {
        case battle::MagicSchool::Fire: return 1;
        case battle::MagicSchool::Nature: return 2;
        case battle::MagicSchool::Air: return 4;
        case battle::MagicSchool::Thunder: return 4;
        case battle::MagicSchool::Water: return 5;
        case battle::MagicSchool::Illusion: return 6;
        case battle::MagicSchool::Wolf: return 7;
        case battle::MagicSchool::Tiger: return 8;
        case battle::MagicSchool::Aurochs: return 9;
        case battle::MagicSchool::Time: return TimeBatch;
        default: break;
        }
    }
    switch (Spell)
    {
    case SpellKind::FireBolt:
    case SpellKind::FireRing:
    case SpellKind::FireEdge:
    case SpellKind::Ward:
        return 1;
    case SpellKind::NatureSnare:
    case SpellKind::NatureBark:
    case SpellKind::NatureBear:
    case SpellKind::Mend:
        return 2;
    default:
        return 0;
    }
}

FLinearColor BatchColor(int32 Index)
{
    if (Index >= FirstDetailBatch && Index < FirstPersistentBatch)
        return FMath::Lerp(BatchColor(DetailPalettes[Index - FirstDetailBatch]), FLinearColor::White, .29f);
    switch (Index)
    {
    case TimeBatch: return FLinearColor(.29f, .90f, .76f);
    case StoneChipBatch: return FLinearColor(.37f, .31f, .25f);
    case GraveHarvestBatch: return FLinearColor(.012f, .010f, .016f);
    case FireGlowBatch: return FLinearColor(1.f, .30f, .025f);
    case TornadoDustBatch: return FLinearColor(.53f, .41f, .28f);
    case EmberBatch: return FLinearColor(1.f, .48f, .035f);
    case ForestBatch: return FLinearColor(.12f, .32f, .07f);
    case LightAuraBatch: return FLinearColor(1.f, .61f, .17f);
    case GrassBatch: return FLinearColor(.14f, .69f, .035f);
    case PoisonBladeBatch: return FLinearColor(.24f, .91f, .09f);
    case GraniteAuraBatch: return FLinearColor(.36f, .55f, .68f);
    case NetBatch: return FLinearColor(.48f, .22f, .78f);
    case WindBatch: return FLinearColor(.58f, .79f, .94f);
    case StoneWallBatch: return FLinearColor(.29f, .25f, .20f);
    case 1: return FLinearColor(1.f, .22f, .025f);
    case 2: return FLinearColor(.29f, .85f, .14f);
    case 4: return FLinearColor(.65f, .88f, 1.f);
    case 5: return FLinearColor(.12f, .65f, 1.f);
    case 6: return FLinearColor(1.f, .82f, .08f);
    case 7: return FLinearColor(.57f, .75f, .96f);
    case 8: return FLinearColor(1.f, .68f, .17f);
    case 9: return FLinearColor(.61f, .40f, .20f);
    default: return FLinearColor(.66f, .26f, .97f);
    }
}

int32 DetailBatchIndex(SpellKind Spell)
{
    const int32 Palette = BatchIndex(Spell);
    for (int32 Index = 0; Index < DetailPaletteCount; ++Index)
        if (DetailPalettes[Index] == Palette)
            return FirstDetailBatch + Index;
    return FirstDetailBatch;
}

int32 PersistentBatchIndex(SpellKind Spell)
{
    switch (Spell)
    {
    case SpellKind::BookFireLightImmunity:
    case SpellKind::BookAirLightImmunity:
    case SpellKind::BookIllusionLightImmunity:
    case SpellKind::BookNatureLightImmunity:
    case SpellKind::BookWaterLightImmunity: return LightAuraBatch;
    case SpellKind::NatureSnare: return GrassBatch;
    case SpellKind::BookGravePoisonWeapon: return PoisonBladeBatch;
    case SpellKind::BookAurochsGraniteArmor: return GraniteAuraBatch;
    case SpellKind::BookGraveMagicNet: return NetBatch;
    case SpellKind::BookAirStrongWind: return WindBatch;
    case SpellKind::BookAurochsStoneSquall: return StoneWallBatch;
    default: return INDEX_NONE;
    }
}

void AppendPersistent(TArray<FTransform>& Out, SpellKind Spell, const FTransform& Anchor, double Tick, uint64 Seed)
{
    const FVector At = Anchor.GetLocation();
    const double Time = Tick * .05;
    const double Phase = double(Seed % 211) * .93;
    const int32 Remaining = MaxPersistentInstancesPerBatch - Out.Num();
    if (Remaining <= 0)
        return;
    switch (PersistentBatchIndex(Spell))
    {
    case LightAuraBatch:
    case GraniteAuraBatch:
    {
        const bool bLight = Spell != SpellKind::BookAurochsGraniteArmor;
        const double Pulse = .94 + .06 * FMath::Cos(Time * 4.1 + Phase);
        const FVector Scale = bLight ? FVector(.86, .86, .72) : FVector(.62, .62, .37);
        const double Height = bLight ? 27. : 108.;
        Out.Emplace(FQuat(FVector::UpVector, Phase + Time * .66), At + FVector::UpVector * Height, Scale * Pulse);
        break;
    }
    case GrassBatch:
        if (Remaining >= 3)
            for (int32 Sprout = 0; Sprout < 3; ++Sprout)
            {
                const double Angle = Phase + Sprout * 2.4;
                const double Wave = FMath::Sin(3.1 * Time + Angle);
                const double Height = 25. + 13. * Wave + 4. * Sprout;
                const FVector Base = At + Radial(Angle) * (28. + 9. * Sprout);
                Out.Emplace(FRotator(6. + 18. * Wave, FMath::RadiansToDegrees(Angle), 7.).Quaternion(),
                    Base + FVector::UpVector * (Height * .42), FVector(.48, .48, .01 * Height));
            }
        break;
    case PoisonBladeBatch:
        Out.Add(Anchor);
        break;
    case NetBatch:
    {
        constexpr int32 Cords = 6, Links = 5;
        if (Remaining < Cords * Links)
            break;
        const double Lift = 115. + 68. * FMath::Sin(Time * 2.25 + Phase);
        for (int32 Cord = 0; Cord < Cords; ++Cord)
        {
            const double Side = Cord % 2 == 0 ? 1. : -1.;
            const double Track = (Cord / 2 - 1) * 157.;
            const auto Node = [&](double U)
            {
                const double Arch = FMath::Sin(UE_PI * U);
                const FVector Local(550. * (U - .5), Track + Side * (174. * (U - .5) + 77. * Arch),
                    37. + (Lift + 156.) * Arch + 143. * U);
                return Anchor.TransformPosition(Local);
            };
            FVector From = Node(0.);
            for (int32 Link = 1; Link <= Links; ++Link)
            {
                const FVector To = Node(double(Link) / Links);
                Stroke(Out, From, To, 8. + 3. * FMath::Sin(Time * 4. + Link + Cord));
                From = To;
            }
        }
        break;
    }
    case WindBatch:
        if (Remaining >= 12)
            for (int32 Streak = 0; Streak < 12; ++Streak)
            {
                const double Travel = FMath::Fmod(Time * (.64 + .04 * (Streak % 3)) + Streak * .618034 + Phase, 1.);
                const double Sweep = Phase + Time * 4. + Streak * 2.4;
                const FVector From = Anchor.TransformPosition(FVector(2100. * (Travel - .5),
                    (Streak / 3 - 1.5) * 144. + 57. * FMath::Sin(Sweep),
                    218. + 109. * (Streak % 3) + 26. * FMath::Sin(Sweep)));
                const double Length = 36. + 282. * FMath::Sin(UE_PI * Travel);
                const FVector To = From + Anchor.TransformVector(FVector(Length, 30. * FMath::Cos(Sweep), 19. * FMath::Sin(Sweep)));
                Stroke(Out, From, To, 4. + 6. * FMath::Sin(UE_PI * Travel));
            }
        break;
    default:
        break;
    }
}

void AppendStoneWall(TArray<FTransform>& Out, const FVector& Center, battle::SpellCircle Circle, int32 Result,
    uint64 Seed, TFunctionRef<double(const FVector&)> GroundHeight)
{
    const bool bWide = Circle == battle::SpellCircle::Power || Result > 0;
    const int32 Rows = bWide ? 14 : 8;
    if (Out.Num() + 2 * Rows > MaxPersistentInstancesPerBatch)
        return;
    const double Width = bWide ? 2000. : 1000.;
    const double HalfDepth = Result > 0 ? 200. : 100.;
    const double Spacing = Width / Rows;
    const double Phase = double(Seed % 97);
    for (int32 Row = 0; Row < Rows; ++Row)
        for (int32 Layer = 0; Layer < 2; ++Layer)
        {
            const double Wave = Phase + Row * 2.4 + Layer * 1.8;
            const double Height = Layer ? 102. + 34. * FMath::Cos(Wave) : 114. + 19. * FMath::Sin(Wave);
            FVector Site = Center + FVector(Spacing * (Row + .5 + .11 * FMath::Sin(Wave)) - Width * .5,
                HalfDepth * (Layer ? .41 : -.24) + 27. * FMath::Sin(Wave * 1.6), 0.);
            Site.Z = GroundHeight(Site) + Height * .32 + Layer * 21.;
            Out.Emplace(FRotator(22. * FMath::Sin(Wave), 24. * FMath::Cos(Wave), 19. * FMath::Cos(Wave * 1.4)).Quaternion(),
                Site, FVector(Spacing * (1.14 + .14 * FMath::Sin(Wave)) / 85.,
                    HalfDepth * (1.08 + .19 * FMath::Cos(Wave)) / 76., Height / 100.));
        }
}

double PulseDuration(SpellKind Spell)
{
    switch (Spell)
    {
    case SpellKind::FireBolt: return 6. * AnimationTimeScale;
    case SpellKind::BookGraveWingedDemon: return DemonDiveTicks / DemonContact;
    case SpellKind::BookAirTornado: return 32. * AnimationTimeScale;
    case SpellKind::BookFirePillar: return 24. * AnimationTimeScale;
    default: return DurationTicks;
    }
}

double WindupPhase(double TicksSinceDue)
{
    return FMath::Clamp((battle::MagicWindupTicks + TicksSinceDue) /
        (battle::MagicWindupTicks * AnimationTimeScale), 0., 1.);
}

void AppendWingedDemon(TArray<FTransform>& Bodies, TArray<FTransform>& Left, TArray<FTransform>& Right,
    TArray<FTransform>& Smoke, const FVector& Hand, const FVector& Victim, double Progress, bool bHitAtContact)
{
    if (Progress < 0. || Progress >= 1.)
        return;
    constexpr double Contact = DemonContact;
    const FVector Chest = Victim + FVector(0., 0., 90.);
    const FVector Bearing = (Hand - Victim).GetSafeNormal2D(UE_DOUBLE_SMALL_NUMBER, FVector::BackwardVector);
    const FVector Forward = -Bearing;
    const FVector Portal = Chest + Bearing * 225. + FVector::UpVector * 365.;
    const FVector Across = FVector::CrossProduct(FVector::UpVector, Bearing);
    const double T = Progress / Contact;
    FVector At;
    FQuat Facing;
    if (Progress >= Contact)
    {
        const double Fade = (Progress - Contact) / (1. - Contact);
        if (bHitAtContact)
            for (int32 I = 0; I < 5; ++I)
            {
                const FVector Ray = Radial(I * 2. * PI / 5.);
                const FVector Spark = Chest + Ray * (12. + 55. * Fade) + FVector::UpVector * (40. * Fade);
                Stroke(Smoke, Spark, Spark + (Ray + FVector::UpVector) * (31. * (1. - Fade)), 12. * (1. - Fade));
            }
        const double Lift = bHitAtContact ? 200. * Fade * Fade : 240. * Fade;
        At = Chest + Forward * (230. * Fade) + FVector::UpVector * Lift;
        const FQuat ContactFacing = (Chest - Portal - FVector::UpVector * (48. * UE_PI)).Rotation().Quaternion();
        const FQuat Climb = (Forward + FVector::UpVector * (1.4 * Fade)).Rotation().Quaternion();
        Facing = FQuat::Slerp(ContactFacing, Climb, FMath::SmoothStep(0., .45, Fade));
    }
    else
    {
        if (T < .65)
        {
            const double Radius = 90. * (1. - FMath::SmoothStep(.25, .65, T));
            for (int32 I = 0; I < 12; ++I)
            {
                const auto Rim = [&](int32 N)
                {
                    const double Angle = N * UE_TWO_PI / 12.;
                    return Portal + Radius * (Across * FMath::Cos(Angle) + FVector::UpVector * FMath::Sin(Angle));
                };
                Stroke(Smoke, Rim(I), Rim(I + 1), 8.);
            }
        }
        const double Dive = FMath::SmoothStep(.15, 1., T);
        At = FMath::Lerp(Portal, Chest, Dive) + FVector::UpVector * (48. * FMath::Sin(UE_PI * Dive));
        const FVector Velocity = Chest - Portal + FVector::UpVector * (48. * UE_PI * FMath::Cos(UE_PI * Dive));
        Facing = Velocity.Rotation().Quaternion();
    }
    const double Fold = FMath::SmoothStep(.48, .91, T) *
        (1. - FMath::SmoothStep(Contact, Contact + .07, Progress));
    const double Beat = FMath::DegreesToRadians((36. - 19. * Fold) * FMath::Sin(6. * UE_PI * T) - 25. * Fold);
    const double Scale = 1. - FMath::SmoothStep(.92, 1., Progress);
    Bodies.Emplace(Facing, At, FVector(Scale));
    for (double Side : {-1., 1.})
    {
        const FVector Shoulder = At + Facing.RotateVector(Scale * FVector(4., Side * 16., 8.));
        const FQuat Sweep(FVector::UpVector, Side * FMath::DegreesToRadians(30. * Fold));
        (Side < 0. ? Left : Right).Emplace(Facing * Sweep * FQuat(FVector::ForwardVector, Side * Beat),
            Shoulder, FVector(Scale));
    }
}

void AppendGraveHarvest(TArray<FTransform>& Out, const FVector& Body, const FVector& Mage, double Progress)
{
    if (Progress < 0. || Progress >= 1.)
        return;
    const FVector Drift = FVector::CrossProduct(FVector::UpVector, Mage - Body).GetSafeNormal();
    const double Arc = FMath::Clamp(FVector::Dist2D(Body, Mage) * .17, 95., 280.);
    for (int32 Wisp = 0; Wisp < 7; ++Wisp)
    {
        const double Lag = Wisp * .016;
        const double T = FMath::Clamp((Progress - Lag) / (1. - Lag), 0., 1.);
        const double Blend = FMath::SmoothStep(0., 1., T);
        const double Width = FMath::Lerp(.6, 1., FMath::SmoothStep(0., .20, T)) *
            (1. - FMath::SmoothStep(.74, 1., T));
        if (Width <= .01)
            continue;
        const double Angle = Wisp * 2.4 + T * 7.;
        const double Radius = (10. + Wisp * 3.) * Width;
        const FVector Center = FMath::Lerp(Body, Mage, Blend) +
            FVector::UpVector * (4. * T * (1. - T) * Arc);
        const FVector Offset = Radius * (FMath::Cos(Angle) * Drift + FMath::Sin(Angle) * FVector::UpVector);
        const double Size = Width * (.51 - Wisp * .042);
        Out.Emplace(FRotator(Wisp * 19., T * 220., Wisp * 13.).Quaternion(),
            Center + Offset, FVector(Size * 1.25, Size, Size * .86));
    }
}

void AppendElementImpact(TArray<FTransform>& Out, SpellKind Spell, const FVector& Center, double Progress)
{
    if (Progress < 0. || Progress >= 1.)
        return;
    const double Rise = FMath::SmoothStep(0., .24, Progress);
    const double Fade = 1. - FMath::SmoothStep(.63, 1., Progress);
    if (Spell == SpellKind::BookFirePillar)
    {
        const double Height = 410. * (.38 + .62 * Rise);
        for (int32 Index = 0; Index < 11; ++Index)
        {
            const double Angle = Index * 2.4 + Progress * 8.;
            const FVector Side = Radial(Angle);
            const double Z = ((Index * 5) % 8) * .075;
            const double Flicker = .90 + .10 * FMath::Sin(Progress * 38. + Index);
            const FVector Base = Center + Side * (Index * 5.) + FVector(0, 0, Height * Z);
            Stroke(Out, Base, Center + Side * (12. + Index * 3.) +
                FVector(0, 0, Height * (.59 + Z * .71) * Flicker), (78. - Index * 4.) * Fade);
        }
        return;
    }
    if (Spell != SpellKind::BookAirTornado)
        return;

    // Several staggered turns of dust make a funnel over the hit formation.
    // The top ejects isolated debris tangentially as the vortex breaks up.
    for (int32 Index = 0; Index < 42; ++Index)
    {
        const double Level = double(Index % 14) / 13.;
        const double Angle = UE_DOUBLE_PI * (2.9 * Level + (Index / 14) * (2. / 3.) + Progress * 2.8);
        const double Width = 45. + Level * (240. + 55. * Progress);
        const double Height = 390. * Level * (.6 + .4 * Rise) + 10.;
        const FVector Position = Center + Radial(Angle) * Width + FVector(0, 0, Height);
        const FVector Tangent = Radial(Angle + .5 * UE_DOUBLE_PI);
        const double DustSize = (42. + 18. * Level) * Fade;
        Stroke(Out, Position - Tangent * (DustSize * .95), Position + Tangent * (DustSize * .95) +
            FVector(0, 0, 14. * Fade), DustSize);
    }
    for (int32 Index = 0; Index < 7; ++Index)
    {
        const double Angle = Index * 2.4 + 8. * Progress;
        const double Arc = FMath::Sin(UE_DOUBLE_PI * .5 * Progress);
        const FVector Position = Center + Radial(Angle) * (70. + 275. * Progress) +
            FVector(0, 0, 20. + Arc * (180. + 19. * Index));
        Out.Emplace(FRotator(153. * Progress + 32. * Index, 44. * Index, 185. * Progress).Quaternion(),
            Position, FVector(.17, .11, .13) * Fade);
    }
}

void AppendWallDispersal(TArray<FTransform>& Out, const FVector& Center, const FVector& HalfExtent, double Progress)
{
    if (Progress < 0. || Progress >= 1.)
        return;
    constexpr int32 Count = 32;
    const double Fade = 1. - FMath::SmoothStep(.4, 1., Progress);
    for (int32 I = 0; I < Count; ++I)
    {
        const double Across = (I % 8) * (2. / 7.) - 1.;
        const double Height = (I / 8) * (2. / 3.) - 1.;
        const double Side = I % 2 ? 1. : -1.;
        const bool bAlongX = HalfExtent.X > HalfExtent.Y;
        const FVector Origin(bAlongX ? Across * HalfExtent.X : Side * HalfExtent.X,
            bAlongX ? Side * HalfExtent.Y : Across * HalfExtent.Y, Height * HalfExtent.Z);
        const FVector Travel(bAlongX ? Across * 160. : Side * 120.,
            bAlongX ? Side * 120. : Across * 160., (130. - Height * 100.) * Progress);
        const FVector Position = Center + Origin + Travel * Progress;
        const double Size = (.18 + .10 * (I % 4)) * Fade;
        Out.Emplace(FRotator(90. * Progress * Side, I * 41., 60. * Height).Quaternion(), Position,
            FVector(Size, .75 * Size, 1.2 * Size));
    }
}

FVector CastingHand(SpellKind Spell, double Windup)
{
    if (Spell == SpellKind::GraveRaise)
        return FMath::Lerp(FVector(-5, -37, 79), FVector(18, -38, 101), FMath::SmoothStep(.3, .7, Windup));
    const FVector Draw = FMath::Lerp(FVector(12, -32, 99), FVector(-18, -43, 150),
        FMath::SmoothStep(0., .27, Windup));
    return FMath::Lerp(Draw, FVector(55, -29, 138), FMath::SmoothStep(.31, .48, Windup));
}

void AppendWindup(TArray<FTransform>& Out, SpellKind Spell, const FVector& Source,
    const FVector& Target, double Windup)
{
    if (Spell == SpellKind::FireBolt)
    {
        if (Windup < FireRelease)
        {
            const double Size = .10 + .22 * FMath::SmoothStep(.06, .30, Windup);
            Out.Emplace(FRotator(24, Windup * 180., 28).Quaternion(), Source, FVector(Size));
            return;
        }
        const FVector Up = FVector::UpVector;
        const FVector Impact = Target + Up * 108.;
        const FVector Side = FVector::CrossProduct(Up, (Impact - Source).GetSafeNormal2D());
        const double T = FMath::Clamp((Windup - FireRelease) / (1. - FireRelease), 0., 1.);
        const auto Flight = [&](double At)
        {
            return FMath::Lerp(Source, Impact, At) + Up * (152. * FMath::Sin(At * UE_PI));
        };
        Out.Emplace(FRotator(24., 180. * Windup, 32.).Quaternion(), Flight(T), FVector(.33));
        const double Step = FMath::Min(.04, 31. / FMath::Max(1., FVector::Dist(Source, Impact)));
        for (int32 I = 1; I <= 4 && T > Step * I; ++I)
        {
            const double At = T - Step * I;
            const FVector Drift = Side * (I % 2 ? I : -I) + Up * I;
            Stroke(Out, Flight(At) + Drift, Flight(At + Step * .65) + Drift, 9. - I);
        }
    }
    else if (Spell == SpellKind::GraveRaise)
    {
        const double Travel = FMath::SmoothStep(.30, .88, Windup);
        const FVector Soul = FMath::Lerp(Source, Target + FVector(0, 0, 44), Travel)
            + FVector(0, 0, 55. * FMath::Sin(Travel * UE_PI));
        Out.Emplace(FQuat::Identity, Soul, FVector(.13, .13, .20));
    }
}

void AppendPulse(TArray<FTransform>& Out, SpellKind Spell, const FVector& Source, const FVector& Target,
    double Progress, bool bSucceeded)
{
    if (!(Progress >= 0. && Progress < 1.))
        return;

    const FVector Up = FVector::UpVector;
    const double Fade = FMath::Min(1., (1. - Progress) * 4.);
    const double Lift = FMath::Sin(Progress * UE_PI);
    FVector Forward = (Target - Source).GetSafeNormal2D();
    if (Forward.IsNearlyZero())
        Forward = FVector::ForwardVector;
    const FVector Side = FVector::CrossProduct(Up, Forward);

    switch (Spell)
    {
    case SpellKind::FireBolt:
    {
        const FVector Impact = Target + Up * 108.;
        const double Burst = Progress;
        if (bSucceeded)
            Out.Emplace(FQuat::Identity, Impact, FVector(.39 * (1. - Burst)));
        for (int32 I = 0; I < 5; ++I)
        {
            const double Angle = I * UE_TWO_PI / 5.;
            const FVector Ray = Side * FMath::Cos(Angle) + Up * FMath::Sin(Angle);
            const FVector Spark = Impact + Ray * (10. + (bSucceeded ? 25. : 59.) * Burst)
                - Forward * (bSucceeded ? 0. : 27. * Burst);
            Stroke(Out, Spark, Spark + Ray * (17. - 10. * Burst), 7. * (1. - Burst));
        }

        break;
    }
    case SpellKind::FireRing:
        for (int32 I = 0; I < 10; ++I)
        {
            const FVector Ray = Radial(I * UE_TWO_PI / 10.);
            const FVector Foot = Target + Ray * (35. + 305. * Progress) + Up * 9.;
            Stroke(Out, Foot, Foot + Ray * 30. + Up * (48. + 58. * Lift), 26. * Fade);
        }
        break;
    case SpellKind::FireEdge:
        for (int32 I = 0; I < 5; ++I)
        {
            const FVector Foot = Target + Side * ((I - 2.) * 42.) + Forward * (120. * Progress - 60.) + Up * 20.;
            Stroke(Out, Foot, Foot + Forward * 65. + Up * (70. + 28. * I), 16. * Fade);
        }
        break;
    case SpellKind::GraveRaise:
    {
        const double T = bSucceeded ? FMath::SmoothStep(.03, .48, Progress) : 0.;
        const FVector Soul = FMath::Lerp(Source, Target, T) + Up * (bSucceeded ?
            44. + 59. * FMath::SmoothStep(.26, .85, Progress) : 44. - 34. * Progress);
        const double Scale = (bSucceeded ? .17 : .17 * (1. - Progress)) * Fade;
        Out.Emplace(FQuat::Identity, Soul, FVector(Scale, Scale, Scale * 1.45));
        break;
    }
    case SpellKind::GraveGloom:
    case SpellKind::Dread:
    case SpellKind::Wither:
        for (int32 I = 0; I < 8; ++I)
        {
            const double Angle = I * UE_TWO_PI / 8. + Progress;
            const double Radius = 180. - 75. * Progress;
            const FVector Crown = Target + Radial(Angle) * Radius + Up * (172. - 36. * Progress);
            Stroke(Out, Crown, Crown + Radial(Angle + UE_PI * .5) * 50. - Up * (62. + 45. * Lift),
                32. * Fade);
        }
        break;
    case SpellKind::GraveSurge:
        for (int32 I = 0; I < 6; ++I)
        {
            const FVector Foot = FMath::Lerp(Source, Target, Progress) + Side * ((I - 2.5) * 37.) + Up * 8.;
            Stroke(Out, Foot, Foot - Forward * 52. + Up * (95. - 17. * FMath::Abs(I - 2.5)), 19. * Fade);
        }
        break;
    case SpellKind::NatureSnare:
        for (int32 I = 0; I < 6; ++I)
        {
            const double Angle = I * UE_TWO_PI / 6.;
            const FVector Root = Target + Radial(Angle) * (185. - 55. * Progress) + Up * 7.;
            const FVector Bend = Target + Radial(Angle + .32) * 98. + Up * (25. + 46. * Lift);
            const FVector Tip = Target + Radial(Angle + .75) * (90. - 55. * Progress) + Up * (42. + 96. * Progress);
            Stroke(Out, Root, Bend, 15. * Fade);
            Stroke(Out, Bend, Tip, 10. * Fade);
        }
        break;
    case SpellKind::NatureBark:
    case SpellKind::Ward:
    case SpellKind::Mend:
        for (int32 I = 0; I < 7; ++I)
        {
            const FVector Ray = Radial(I * UE_TWO_PI / 7.);
            const FVector Base = Target + Ray * (98. + 18. * Lift) + Up * 9.;
            Stroke(Out, Base, Base - Ray * 22. + Up * (106. + 54. * Lift), 39. * Fade);
        }
        break;
    case SpellKind::NatureBear:
        // A broad paw and four separate toes rise together above the recipient.
        {
            const FVector Pad = Target + Up * (89. + 86. * Progress);
            const FQuat Rotation = Forward.Rotation().Quaternion();
            Out.Emplace(Rotation, Pad, FVector(.92, 1.25, .48) * Fade);
            for (int32 I = 0; I < 4; ++I)
            {
                const double Offset = I - 1.5;
                const FVector Toe = Pad + Side * (Offset * 31.)
                    + Forward * (66. - 15. * FMath::Abs(Offset)) + Up * 25.;
                Out.Emplace(Rotation, Toe, FVector(.49, .28, .34) * Fade);
            }
        }
        break;
    default:
        break;
    }
}
}
