#pragma once

#include "CoreMinimal.h"
#include "RegimentBattlefieldEffects.h"
#include "UObject/StrongObjectPtr.h"

class AActor;
class UMaterialBillboardComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UTexture2D;
class FRegimentSmokePresentation
{
public:
    ~FRegimentSmokePresentation();
    void ObserveStep(const battle::World& World, const FVector& Origin, battle::MarchTerrain Terrain, const FVector& Camera)
    {
        Effects.ObserveStep(World, Origin, Terrain, Camera);
    }
    void PlaceMusketMuzzle(uint64 Shooter, uint64 Born, const FVector& Muzzle, const FVector& Aim)
    {
        Effects.PlaceMusketMuzzle(Shooter, Born, Muzzle, Aim);
    }
    void ObserveGroundStrike(const battle::World& World, const FVector& Origin, const FVector& Camera,
        const FVector& Endpoint, const FVector& Direction, uint64 Arrival)
    {
        Effects.ObserveGroundStrike(World, Origin, Camera, Endpoint, Direction, Arrival);
    }
    void Update(AActor& Owner, const FVector& Origin, const battle::World& World, const FRegimentEffectView& View,
        double PostBattleTicks);
    bool HasVisiblePuffs() const { return !Sprites.IsEmpty(); }
    bool HasActivePuffs(uint64 Tick, double PostBattleTicks) const
    {
        return Effects.HasActivePuffs(Tick, PostBattleTicks);
    }
    void Clear();

private:
    struct FPuff
    {
        TWeakObjectPtr<UMaterialBillboardComponent> Billboard;
        TWeakObjectPtr<UMaterialInstanceDynamic> Material;
        FLinearColor Tint = FLinearColor::Transparent;
        FVector2f Extent = FVector2f::ZeroVector;
        bool bVisible = false;
    };

    FRegimentBattlefieldEffects Effects;
    TArray<FRegimentEffectSprite> Sprites;
    TStaticArray<FPuff, FRegimentBattlefieldEffects::MaxPuffs> Pool;
    TStrongObjectPtr<UMaterialInterface> BaseMaterial;
    TStrongObjectPtr<UTexture2D> Texture;
    TStrongObjectPtr<UTexture2D> GroundStrikeTexture;
    bool bTriedResources = false;
};
