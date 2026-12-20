#pragma once

#include "Components/MaterialBillboardComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Texture2D.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/StrongObjectPtr.h"

namespace RegimentAreaSpells
{
enum class ELayer : uint8 { Storm, Snow, Flame, Smoke, Embers, Leaves, Pollen, Count };

inline bool IsBlizzardBackfire(const battle::MagicEffectState& Effect)
{
    return Effect.spell == battle::SpellKind::BookWolfBlizzard && Effect.result < 0 && bool(Effect.unit);
}

constexpr bool UsesAreaPresentation(battle::SpellKind Spell)
{
    using battle::SpellKind;
    return Spell == SpellKind::BookWolfBlizzard || Spell == SpellKind::BookFireWall ||
        Spell == SpellKind::BookNatureForest;
}

struct FLayer
{
    const TCHAR* Tag;
    float HalfWidth;
    float HalfHeight;
    FLinearColor Tint;
};

const FLayer Layers[] = {
    {TEXT("SpellStorm"),  306.f, 220.f, FLinearColor(.72f, .82f, .91f)},
    {TEXT("SpellSnow"),   183.f, 150.f, FLinearColor(2.9f, 3.2f, 3.55f)},
    {TEXT("SpellFlame"),   95.f, 183.f, FLinearColor(1.70f, 1.12f, .84f)},
    {TEXT("SpellSmoke"),  178.f, 147.f, FLinearColor(.086f, .073f, .065f)},
    {TEXT("SpellEmbers"), 101.f, 135.f, FLinearColor(3.2f, 1.58f, .76f)},
    {TEXT("SpellLeaves"), 184.f, 137.f, FLinearColor(.86f, 1.13f, .99f)},
    {TEXT("SpellPollen"), 140.f, 112.f, FLinearColor(2.2f, 3.8f, .62f)},
};
static_assert(UE_ARRAY_COUNT(Layers) == int32(ELayer::Count));

UTexture2D* MakeTexture(ELayer Layer, int32 Variant)
{
    constexpr int32 Size = 128;
    const bool bFire = Layer == ELayer::Flame;
    const bool bFoliage = Layer == ELayer::Leaves;
    const bool bSnow = Layer == ELayer::Snow;
    const bool bPoints = bSnow || bFoliage || Layer == ELayer::Embers || Layer == ELayer::Pollen;
    const FVector2D Seed(24.1 + Variant * 12.2, 63.7 - Variant * 19.8);
    const auto Noise = [&](FVector2D P, double Scale) { return FMath::PerlinNoise2D(P * Scale + Seed); };
    TArray<FColor> Pixels;
    Pixels.SetNumUninitialized(Size * Size);
    FRandomStream Random(8937 + int32(Layer) * 1129 + Variant * 301);
    struct FPoint { FVector2D Center; double Radius; double Brightness; };
    TArray<FPoint> Points;
    if (bPoints)
        for (int32 I = 0, Count = bFoliage ? 230 : bSnow ? 40 : 17; I < Count; ++I)
        {
            const FVector2D Center(Random.FRandRange(-.86f, .86f), Random.FRandRange(-.84f, .84f));
            if (!bFoliage || Center.SizeSquared() + .68 * Noise(Center, 2.8) < .76)
                Points.Add({Center, bFoliage ? Random.FRandRange(.026f, .082f) : Random.FRandRange(.017f, .044f),
                    bFoliage ? Random.FRandRange(.65f, 1.f) : Random.FRandRange(.45f, 1.f)});
        }
    for (int32 Y = 0; Y < Size; ++Y)
        for (int32 X = 0; X < Size; ++X)
        {
            const FVector2D P(2. * (X + .5) / Size - 1., 2. * (Y + .5) / Size - 1.);
            const double Height = .5 * (1. - P.Y);
            const double Edge = FMath::SmoothStep(0., .22, 1. - FMath::Max(FMath::Abs(P.X), FMath::Abs(P.Y)));
            double Alpha = 0.;
            FLinearColor Color = FLinearColor::White;
            if (bFire)
            {
                const double Turbulence = Noise(P, 2.4) + .43 * Noise(P, 6.8) + .17 * Noise(P, 16.);
                const double Width = .77 - .55 * Height;
                const double Lean = (.19 - .36 * Variant) * Height;
                const double Warp = (.12 + .29 * Height) * Turbulence;
                const double Radial = (P.X - Lean + Warp) / Width;
                const double Filaments = Noise(FVector2D(P.X * 1.6 + .5 * Turbulence, P.Y * .62), 4.1);
                const double Body = FMath::Clamp(1. - Radial * Radial + .96 * Filaments - .62 * Height, 0., 1.);
                Alpha = FMath::SmoothStep(.04, .63, Body) *
                    FMath::SmoothStep(-.02, .25, Height + .095 * Turbulence) *
                    (1. - FMath::SmoothStep(.65, 1., Height + Turbulence * .2));
                const double Heat = (1. - FMath::SmoothStep(.10, .82, Height)) * FMath::SmoothStep(.22, 1., Body);
                Color = FMath::Lerp(FLinearColor(.93f, .088f, .004f), FLinearColor(1.f, .87f, .27f), float(Heat));
            }
            else if (bPoints)
            {
                const double Stretch = bSnow ? .37 : bFoliage ? .66 : Layer == ELayer::Embers ? .65 : 1.;
                const double Slant = bSnow ? -1.12 : bFoliage ? .64 - 1.28 * Variant : -.52;
                for (const auto& Point : Points)
                {
                    const FVector2D D = P - Point.Center;
                    const FVector2D Tail((D.X - Slant * D.Y) * Stretch, D.Y - .22 * D.X);
                    const double RadiusSq = Tail.SizeSquared() / FMath::Square(Point.Radius);
                    const double Value = Point.Brightness * FMath::Max(0., 1. - RadiusSq);
                    if (Value > Alpha && bFoliage)
                        Color = FMath::Lerp(FLinearColor(.013f, .078f, .029f), FLinearColor(.37f, .55f, .13f),
                            float(FMath::Clamp(.15 - Point.Center.Y * .49 + (Point.Brightness - .65) * 1.58, 0., 1.)));
                    Alpha = FMath::Max(Alpha, Value);
                }
                if (bFoliage)
                    Alpha = FMath::SmoothStep(.02, .50, Alpha) * (.79 + .19 * Alpha);
                if (Layer == ELayer::Embers)
                    Color = FMath::Lerp(FLinearColor(1.f, .22f, .032f), FLinearColor(1.f, .81f, .28f), float(Alpha));
            }
            else
            {
                const double Turbulence = Noise(P, 2.4) + .43 * Noise(P, 6.8) + .17 * Noise(P, 16.);
                const double Contour = FMath::Max(0., 1. - P.SizeSquared() + .23 * Turbulence);
                const double Wisps = Noise(FVector2D(P.X * .49 + .19 * P.Y, P.Y * 1.42), 4.9);
                Alpha = FMath::Clamp(Contour * Contour * (.80 + .69 * Turbulence + .48 * Wisps), 0., .94);
                const float Shade = float(FMath::Clamp(.80 + .24 * Turbulence + .12 * Wisps, .55, 1.));
                Color = FLinearColor(Shade, Shade, Shade);
            }
            Color.A = float(FMath::Clamp(Alpha * Edge, 0., 1.));
            Pixels[Y * Size + X] = Color.ToFColorSRGB();
        }
    const TConstArrayView64<uint8> Bytes(reinterpret_cast<const uint8*>(Pixels.GetData()), Size * Size * sizeof(FColor));
    auto* Texture = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8, NAME_None, Bytes);
    if (Texture)
    {
        Texture->AddressX = TA_Clamp;
        Texture->AddressY = TA_Clamp;
        Texture->NeverStream = true;
        Texture->UpdateResource();
    }
    return Texture;
}

class FPresentation
{
public:
    using FSurface = TFunctionRef<FVector(battle::Vec3)>;

    void Update(AActor& Owner, const battle::World& World, double Tick, FSurface Surface)
    {
        int32 Used[int32(ELayer::Count)]{};
        int32 TreesUsed[int32(ETree::Count)]{};
        const bool bRunning = World.outcome == battle::BattleOutcome::Running;
        if (bRunning)
        {
            int32 Blizzards = 0, Walls = 0;
            const auto IsLiveArea = [&](const battle::MagicEffectState& Effect)
            {
                return !IsBlizzardBackfire(Effect) && (!Effect.expires_tick || World.tick < Effect.expires_tick);
            };
            for (const auto& Effect : World.magic_effects)
                if (IsLiveArea(Effect))
                {
                    Blizzards += Effect.spell == battle::SpellKind::BookWolfBlizzard;
                    Walls += Effect.spell == battle::SpellKind::BookFireWall;
                }
            for (const auto& Effect : World.magic_effects)
            {
                if (!IsLiveArea(Effect))
                    continue;
                switch (Effect.spell)
                {
                case battle::SpellKind::BookWolfBlizzard:
                    Blizzard(Owner, Effect, Tick, Surface, Used, Blizzards);
                    break;
                case battle::SpellKind::BookFireWall:
                    FireWall(Owner, Effect, Tick, Surface, Used, Walls);
                    break;
                case battle::SpellKind::BookNatureForest:
                    if (auto* Active = Groves.FindByPredicate([&](const FGrove& G)
                        { return G.Caster == Effect.caster && G.Site == Effect.location && G.Circle == Effect.circle; }))
                        Active->Seen = Tick;
                    else
                        Groves.Add({Effect.caster, Effect.location, Effect.circle, Tick, Tick});
                    break;
                default:
                    break;
                }
            }
        }
        Groves.RemoveAll([&](const FGrove& Grove) { return !bRunning || Tick - Grove.Seen >= 16.; });
        for (const auto& Grove : Groves)
            Forest(Owner, Grove, Tick, Surface, Used, TreesUsed, Groves.Num());
        HideUnused(Sprites, Used);
        HideUnused(Foliage, TreesUsed);
    }

    void Clear()
    {
        for (auto& Pool : Sprites)
        {
            for (const auto& Sprite : Pool)
                if (auto* Billboard = Sprite.Billboard.Get())
                    Billboard->DestroyComponent();
            Pool.Reset();
        }
        for (auto& Pool : Foliage)
        {
            for (const auto& Handle : Pool)
                if (auto* Component = Handle.Get())
                    Component->DestroyComponent();
            Pool.Reset();
        }
        Groves.Reset();
    }

private:
    enum class ETree : uint8 { Dense, Sparse, Opening, Willow, Hazel, Count };
    struct FGrove
    {
        battle::UnitId Caster;
        battle::Vec3 Site;
        battle::SpellCircle Circle;
        double Born;
        double Seen;
    };
    struct FSprite
    {
        TWeakObjectPtr<UMaterialBillboardComponent> Billboard;
        TWeakObjectPtr<UMaterialInstanceDynamic> Material;
        float Opacity = -1.f;
    };

    TArray<FSprite> Sprites[int32(ELayer::Count)];
    TArray<TWeakObjectPtr<UStaticMeshComponent>> Foliage[int32(ETree::Count)];
    TStrongObjectPtr<UMaterialInterface> Material;
    TStrongObjectPtr<UMaterialInstanceDynamic> HiddenCanopy;
    TStrongObjectPtr<UTexture2D> Textures[int32(ELayer::Count)][2];
    TStrongObjectPtr<UStaticMesh> Trees[int32(ETree::Count)];
    TArray<FGrove> Groves;
    bool bTriedMaterial = false;
    bool bTriedTrees[int32(ETree::Count)]{};

    void EnsureMaterial()
    {
        if (bTriedMaterial)
            return;
        bTriedMaterial = true;
        Material.Reset(LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Engine/EngineMaterials/Widget3DPassThrough_Translucent.Widget3DPassThrough_Translucent")));
    }

    template<class T, size_t N>
    static void HideUnused(TArray<T> (&Pools)[N], const int32 (&Used)[N])
    {
        for (size_t I = 0; I < N; ++I)
            for (int32 Slot = Used[I]; Slot < Pools[I].Num(); ++Slot)
            {
                const auto& Entry = Pools[I][Slot];
                const auto& Handle = [&]() -> const auto&
                {
                    if constexpr (std::is_same_v<T, FSprite>) return Entry.Billboard;
                    else return Entry;
                }();
                if (auto* Component = Handle.Get(); Component && Component->IsVisible())
                    Component->SetVisibility(false);
            }
    }

    static void Setup(AActor& Owner, UPrimitiveComponent& Component)
    {
        Component.SetMobility(EComponentMobility::Movable);
        Component.SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Component.SetCanEverAffectNavigation(false);
        Component.SetAbsolute(true, true, true);
        Owner.AddInstanceComponent(&Component);
        Component.SetupAttachment(Owner.GetRootComponent());
    }

    void Sprite(AActor& Owner, ELayer Layer, int32* Used, const FVector& Position, double Opacity)
    {
        const int32 Index = int32(Layer);
        const auto& Style = Layers[Index];
        auto& Pool = Sprites[Index];
        const int32 Slot = Used[Index]++;
        if (Opacity <= .012)
        {
            if (Pool.IsValidIndex(Slot))
                if (auto* Billboard = Pool[Slot].Billboard.Get(); Billboard && Billboard->IsVisible())
                    Billboard->SetVisibility(false);
            return;
        }
        EnsureMaterial();
        if (!Material)
            return;
        if (Slot >= Pool.Num())
            Pool.SetNum(Slot + 1);
        auto& Entry = Pool[Slot];
        auto* Billboard = Entry.Billboard.Get();
        if (!Billboard)
        {
            const int32 Variant = Slot % 2;
            auto& Texture = Textures[Index][Variant];
            if (!Texture)
                Texture.Reset(MakeTexture(Layer, Variant));
            if (!Texture)
                return;
            Billboard = NewObject<UMaterialBillboardComponent>(&Owner, NAME_None, RF_Transient);
            auto* Instance = UMaterialInstanceDynamic::Create(Material.Get(), Billboard);
            Instance->SetTextureParameterValue(TEXT("SlateUI"), Texture.Get());
            Instance->SetScalarParameterValue(TEXT("OpacityFromTexture"), 1.f);
            FMaterialSpriteElement Element;
            Element.Material = Instance;
            Element.BaseSizeX = Style.HalfHeight * (Variant ? .83f : 1.f);
            Element.BaseSizeY = Style.HalfWidth * (Variant ? .93f : 1.f);
            Setup(Owner, *Billboard);
            Billboard->ComponentTags.Add(FName(Style.Tag));
            Billboard->SetCastShadow(false);
            Billboard->SetElements({Element});
            Billboard->RegisterComponent();
            Entry = {Billboard, Instance};
        }
        const float Alpha = FMath::RoundToFloat(float(FMath::Clamp(Opacity, 0., 1.)) * 120.f) / 120.f;
        if (Alpha != Entry.Opacity)
        {
            FLinearColor Tint = Style.Tint;
            Tint.A = Alpha;
            if (auto* Instance = Entry.Material.Get())
                Instance->SetVectorParameterValue(TEXT("TintColorAndOpacity"), Tint);
            Entry.Opacity = Alpha;
        }
        Billboard->SetWorldLocation(Position);
        if (!Billboard->IsVisible())
            Billboard->SetVisibility(true);
    }

    static FVector PointAt(FSurface Surface, battle::Vec3 Site, double X, double Y, double Z)
    {
        Site.x += float(X);
        Site.y += float(Y);
        return Surface(Site) + FVector::UpVector * Z;
    }

    void Blizzard(AActor& Owner, const battle::MagicEffectState& Effect, double Tick, FSurface Surface,
        int32* Used, int32 Simultaneous)
    {
        // Footprint matches the area queried by BookGroundArea. Fog sits at infantry height
        // and a second bank obscures the same ground from the map camera.
        const double Time = Tick * .05;
        const double Seed = double(Effect.caster.value % 193) * .712;
        const int32 Rows = Simultaneous <= 2 ? 4 : Simultaneous <= 4 ? 3 : 2;
        const int32 Columns = Rows + 1;
        for (int32 Y = 0; Y < Rows; ++Y)
            for (int32 X = 0; X < Columns; ++X)
            {
                const double Phase = Seed + X * 2.76 + Y * 1.96;
                const double Across = 13.1 * (X / double(Columns - 1) - .5) + .43 * FMath::Sin(2.4 * Time + Phase);
                const double Depth = 9.0 * (Y / double(Rows - 1) - .5) + .36 * FMath::Cos(1.7 * Time + Phase);
                Sprite(Owner, ELayer::Storm, Used, PointAt(Surface, Effect.location, Across, Depth,
                    145. + 48. * FMath::Sin(2.1 * Time + Phase)), .87 + .11 * FMath::Cos(2.5 * Time + Phase));
                if (Simultaneous <= 2 && X % 2 == Y % 2)
                    Sprite(Owner, ELayer::Storm, Used, PointAt(Surface, Effect.location, Across + .39, Depth + .32,
                        343. + 72. * FMath::Cos(1.4 * Time + Phase)), .78);
            }
        // Three independent wind lanes carry fine streaks through the full cloud.
        for (int32 I = 0, Count = FMath::Clamp(72 / Simultaneous, 7, 37); I < Count; ++I)
        {
            const double U = FMath::Fmod(I * .61803398875 + Time * (.74 + .08 * (I % 3)) + Seed, 1.);
            const double V = FMath::Fmod(I * .38196601125 + Time * .18 + Seed, 1.);
            const double Fade = FMath::SmoothStep(0., .14, U) * (1. - FMath::SmoothStep(.85, 1., U)) *
                FMath::SmoothStep(0., .12, V) * (1. - FMath::SmoothStep(.88, 1., V));
            Sprite(Owner, ELayer::Snow, Used, PointAt(Surface, Effect.location, 14.8 * (U - .5),
                10.8 * (V - .5), 70. + 81. * (I % 5) + 38. * FMath::Sin(Time * 5. + I)), .99 * Fade);
        }
    }

    void FireWall(AActor& Owner, const battle::MagicEffectState& Effect, double Tick, FSurface Surface,
        int32* Used, int32 Simultaneous)
    {
        // Same terrain rectangle as the projectile and crossing checks, including Power and the lucky roll.
        const bool bPower = Effect.circle == battle::SpellCircle::Power;
        const double Width = bPower ? 20. : 10.;
        const double Depth = Effect.result > 0 ? 2. : 1.;
        const int32 Count = FMath::Clamp(28 / Simultaneous, bPower ? 6 : 4, bPower ? 16 : 9);
        const double Time = Tick * .05;
        for (int32 I = 0; I < Count; ++I)
        {
            const double X = Width * ((I + .5) / Count - .5);
            const double Phase = I * 2.62 + double(Effect.caster.value % 31);
            const double Gust = FMath::Sin(Time * 6.4 + Phase);
            const double Hot = FMath::Sin(Time * 11.6 + Phase * .73);
            for (double Side : {-1., 1.})
                Sprite(Owner, ELayer::Flame, Used, PointAt(Surface, Effect.location, X + Side * .24,
                    Side * Depth * .25 + .16 * Gust, 127. + 47. * Gust + Side * (24. + 21. * Hot)),
                    .77 + .17 * Hot + Side * .04);
            const double Rise = FMath::Fmod(Time * .73 + I * .381966, 1.);
            const double Fade = FMath::Sin(UE_PI * Rise);
            Sprite(Owner, ELayer::Smoke, Used, PointAt(Surface, Effect.location, X + .72 * Rise,
                .17 * Gust + .75 * Depth * Rise, 236. + 488. * Rise), .87 * Fade);
            Sprite(Owner, ELayer::Embers, Used, PointAt(Surface, Effect.location, X + .37 * Rise,
                .24 * Gust + .47 * Depth * Rise, 183. + 315. * Rise), .93 * Fade);
        }
    }

    void Plant(AActor& Owner, ETree Tree, int32* Used, int32* SpritesUsed, FVector Point, double Yaw,
        FVector Size, double Growth, double Tick, int32 Simultaneous)
    {
        static constexpr const TCHAR* Paths[] = {
            TEXT("/BattleScenery/Meshes/WoodEdgeDense.WoodEdgeDense"),
            TEXT("/BattleScenery/Meshes/WoodEdgeSparse.WoodEdgeSparse"),
            TEXT("/BattleScenery/Meshes/WoodEdgeOpening.WoodEdgeOpening"),
            TEXT("/BattleScenery/Meshes/BankWillow.BankWillow"),
            TEXT("/BattleScenery/Meshes/HazelShrub.HazelShrub")
        };
        static_assert(UE_ARRAY_COUNT(Paths) == int32(ETree::Count));
        const int32 Index = int32(Tree);
        if (!bTriedTrees[Index])
        {
            bTriedTrees[Index] = true;
            Trees[Index].Reset(LoadObject<UStaticMesh>(nullptr, Paths[Index]));
        }
        auto* Mesh = Trees[Index].Get();
        if (!Mesh)
            return;
        auto& Pool = Foliage[Index];
        const int32 Slot = Used[Index]++;
        if (Slot >= Pool.Num())
            Pool.AddDefaulted();
        auto* Component = Pool[Slot].Get();
        if (!Component)
        {
            Component = NewObject<UStaticMeshComponent>(&Owner, NAME_None, RF_Transient);
            Setup(Owner, *Component);
            Component->SetStaticMesh(Mesh);
            EnsureMaterial();
            if (Material && Tree != ETree::Hazel)
            {
                if (!HiddenCanopy)
                {
                    HiddenCanopy.Reset(UMaterialInstanceDynamic::Create(Material.Get(), &Owner));
                    HiddenCanopy->SetVectorParameterValue(TEXT("TintColorAndOpacity"), FLinearColor::Transparent);
                }
                for (int32 SlotIndex = 0; SlotIndex < Mesh->GetStaticMaterials().Num(); ++SlotIndex)
                    if (const auto* SlotMaterial = Component->GetMaterial(SlotIndex);
                        SlotMaterial && SlotMaterial->GetName().Contains(TEXT("Canopy")))
                        Component->SetMaterial(SlotIndex, HiddenCanopy.Get());
            }
            Component->ComponentTags.Add(TEXT("SpellGrove"));
            Component->RegisterComponent();
            Pool[Slot] = Component;
        }
        const FBox Bounds = Mesh->GetBoundingBox();
        const FVector Scale = Size / Bounds.GetSize().ComponentMax(FVector(1.)) *
            FVector(.40 + .60 * Growth, .40 + .60 * Growth, Growth);
        const FQuat Rotation(FVector::UpVector, Yaw);
        const FVector Pivot = Rotation.RotateVector(FVector(Bounds.GetCenter().X, Bounds.GetCenter().Y, Bounds.Min.Z) * Scale);
        const FTransform Transform(Rotation, Point - Pivot, Scale);
        Component->SetWorldTransform(Transform);
        if (!Component->IsVisible())
            Component->SetVisibility(true);
        if (Tree == ETree::Hazel)
            return;

        const auto Crown = [&](double X, double Y, double CrownHeight, double Phase)
        {
            const FVector Base = Transform.TransformPosition(FVector(X, Y, Bounds.Min.Z));
            const double Flutter = FMath::Sin(Tick * .091 + Phase);
            const double Z = Size.Z * Growth;
            const FVector Top = Base + Rotation.RotateVector(FVector(13. * Flutter, 7. * Flutter, Z * CrownHeight));
            const double Opacity = FMath::SmoothStep(.13, .86, Growth);
            Sprite(Owner, ELayer::Leaves, SpritesUsed, Top, .96 * Opacity);
            if (Simultaneous <= 4)
                Sprite(Owner, ELayer::Leaves, SpritesUsed,
                    Top + Rotation.RotateVector(FVector(58. * FMath::Cos(Phase), 68. * FMath::Sin(Phase),
                        Z * (.13 + .045 * Flutter))), .96 * Opacity);
            if (Simultaneous <= 2)
                Sprite(Owner, ELayer::Leaves, SpritesUsed, Top + Rotation.RotateVector(
                    FVector(-67. * FMath::Sin(Phase), -61. * FMath::Cos(Phase), -Z * .23)), .84 * Opacity);
        };
        // The compound scenery meshes use these trunk pivots in imported centimetres.
        switch (Tree)
        {
        case ETree::Dense:
            Crown(-300., 40., .71, .8);
            Crown(-165., -135., .61, 2.3);
            Crown(65., 45., .79, 3.8);
            Crown(290., -85., .68, 5.3);
            break;
        case ETree::Sparse:
            Crown(-250., -65., .71, 2.6);
            Crown(190., 45., .82, 4.1);
            break;
        case ETree::Opening:
            Crown(-330., -35., .72, 1.4);
            Crown(330., -115., .68, 4.6);
            break;
        case ETree::Willow:
            Crown(0., 0., .72, 1.9);
            break;
        default:
            break;
        }
    }

    void Forest(AActor& Owner, const FGrove& Grove, double Tick, FSurface Surface, int32* Used,
        int32* TreesUsed, int32 Simultaneous)
    {
        const double Growth = FMath::SmoothStep(0., 17., Tick - Grove.Born) *
            (1. - FMath::SmoothStep(0., 16., Tick - Grove.Seen));
        if (Growth <= .003)
            return;
        const bool bPower = Grove.Circle == battle::SpellCircle::Power;
        // The aim point may be an airborne target or a battlement. Each tree
        // samples the local terrain at its own XY, never the caster's elevation.
        auto Ground = Grove.Site;
        Ground.z = 0.f;
        const auto At = [&](double X, double Y, double Z = 0.) { return PointAt(Surface, Ground, X, Y, Z); };
        const double Seed = double(Grove.Caster.value % 47);
        const auto Grow = [&](ETree Tree, double X, double Y, double Yaw, FVector Size)
        {
            Plant(Owner, Tree, TreesUsed, Used, At(X, Y), Yaw, Size, Growth, Tick, Simultaneous);
        };
        Grow(ETree::Dense, bPower ? -4.7 : -.25, -.31, .044 * FMath::Sin(Seed),
            bPower ? FVector(884., 570., 617.) : FVector(829., 329., 466.));
        if (bPower)
        {
            Grow(ETree::Sparse, 4.05, 2.02, -.17, FVector(829., 459., 547.));
            Grow(ETree::Opening, 3.55, -2.63, .09, FVector(921., 334., 441.));
        }
        Grow(ETree::Willow, bPower ? -6.73 : 3.67, bPower ? 2.76 : .27, .11,
            bPower ? FVector(344., 350., 473.) : FVector(216., 221., 376.));
        for (int32 I = 0, Count = bPower ? 5 : 3; I < Count; ++I)
            Grow(ETree::Hazel, (I - (Count - 1) * .5) * (bPower ? 3.65 : 2.63),
                (I % 2 == 0 ? 1. : -1.) * (bPower ? 3.38 : 1.27), I * 1.32,
                FVector(111. + 17. * I, 89., 78. + 17. * (I % 3)));
        for (int32 I = 0, Count = FMath::Clamp(24 / Simultaneous, 2, bPower ? 9 : 6); I < Count; ++I)
        {
            const double Phase = Tick * .079 + I * 2.39996 + Seed;
            const double X = (I / double(Count - 1) - .5) * (bPower ? 17. : 8.);
            Sprite(Owner, ELayer::Pollen, Used, At(X + .51 * FMath::Sin(Phase),
                (bPower ? 3.4 : 1.26) * FMath::Cos(Phase), 44. + 27. * (I % 4) + 134. * Growth),
                Growth * (.56 + .32 * FMath::Sin(Phase * 1.23)));
        }
    }
};
}
