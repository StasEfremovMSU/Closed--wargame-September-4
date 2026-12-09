#pragma once

#include "Containers/Array.h"
#include "Math/Transform.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtr.h"

class AActor;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMesh;
struct FRegimentAncientFigure;

namespace RegimentFallenSettings
{
bool KeepFallen();
void SetKeepFallen(bool bKeep);
}

FRegimentAncientFigure BuildRegimentArchivedFallen(bool bMounted);

class FRegimentFallenArchive
{
public:
    bool IsEnabled() const { return bEnabled; }
    bool SetEnabled(bool bKeep);
    void Add(const FVector& Location, double Yaw, int32 Side, bool bMounted,
        const FVector& Normal = FVector::UpVector, uint64 UnitId = 0);
    void Remove(uint64 UnitId);
    void Relocate(uint64 UnitId, const FVector& Location, const FVector& Normal);
    void Present(AActor& Owner, UMaterialInterface* Base, UMaterialInterface* Blue, UMaterialInterface* Orange);
    void Destroy();
    int32 Count() const;
    int32 RenderedCount() const;

private:
    void RemoveComponents();

    static constexpr int32 Types = 2;
    static constexpr int32 Sides = 2;
    struct FPlacement
    {
        FVector3f Location;
        FVector3f Normal;
        float Yaw;
        uint64 UnitId;
    };
    TArray<FPlacement> Placements[Types][Sides];
    TWeakObjectPtr<UInstancedStaticMeshComponent> Components[Types][Sides];
    TStrongObjectPtr<UStaticMesh> Meshes[Types];
    int32 PaintSlots[Types] = {INDEX_NONE, INDEX_NONE};
    bool bEnabled = false;
    bool bNeedsPresent = false;
};
