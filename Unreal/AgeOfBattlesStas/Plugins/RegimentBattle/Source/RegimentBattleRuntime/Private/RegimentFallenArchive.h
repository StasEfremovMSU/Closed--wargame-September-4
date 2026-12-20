#pragma once

#include "RegimentAncientFigures.h"
#include "Containers/Map.h"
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

bool RegimentUsesStyledFallen(ERegimentHistoricalFigure Style);
bool RegimentUsesHorseCoat(ERegimentHistoricalFigure Style);
FRegimentAncientFigure BuildRegimentArchivedFallen(bool bMounted,
    ERegimentHistoricalFigure Style = ERegimentHistoricalFigure::None);

class FRegimentFallenArchive
{
public:
    bool IsEnabled() const { return bEnabled; }
    bool SetEnabled(bool bKeep);
    void Add(const FVector& Location, double Yaw, int32 Side, bool bMounted,
        const FVector& Normal = FVector::UpVector, uint64 UnitId = 0,
        ERegimentHistoricalFigure Style = ERegimentHistoricalFigure::None);
    void Remove(uint64 UnitId);
    void Relocate(uint64 UnitId, const FVector& Location, const FVector& Normal);
    void Present(AActor& Owner, UMaterialInterface* Base, UMaterialInterface* Blue, UMaterialInterface* Orange,
        UMaterialInterface* PartMaterial = nullptr);
    void Destroy();
    int32 Count() const;
    int32 RenderedCount() const;

private:
    void RemoveComponents();

    static constexpr int32 Sides = 2;
    struct FPlacement
    {
        FVector3f Location;
        FVector3f Normal;
        float Yaw;
        uint64 UnitId;
    };
    struct FBucket
    {
        TArray<FPlacement> Placements[Sides];
        TWeakObjectPtr<UInstancedStaticMeshComponent> Components[Sides];
        TStrongObjectPtr<UStaticMesh> Mesh;
        int32 PaintSlot = INDEX_NONE;
        int32 CoatSlot = INDEX_NONE;
    };
    TMap<int32, FBucket> Buckets;
    bool bEnabled = false;
    bool bNeedsPresent = false;
};
