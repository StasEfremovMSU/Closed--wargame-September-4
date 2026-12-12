#pragma once

#include "Delegates/Delegate.h"
#include "RegimentMissionAuthoring.h"
#include "Widgets/SWidget.h"

enum class EMissionMapView : uint8 { Authoring, Terrain, Opening };

TSharedRef<SWidget> MakeMissionDeploymentMap(const TOptional<FMissionAuthoringPreview>* Preview,
    EMissionMapView View = EMissionMapView::Authoring);

TSharedRef<SWidget> MakeStaffMapEditor(FMissionPreset& Draft, const TOptional<FMissionAuthoringPreview>* Preview,
    FSimpleDelegate OnChanged, const uint64* Revision = nullptr);

class FStaffMapEdits
{
public:
    explicit FStaffMapEdits(FMissionPreset& InDraft, const uint64* InRevision = nullptr);

    bool IsCurrent() const;
    bool SyncDraft();
    bool CanUndo() const;
    bool Undo();
    TOptional<battle::Obstacle> BrushArea(battle::TerrainFeature Feature, FVector2D A, FVector2D B) const;
    int32 PaintedAreaAt(FVector2D Position) const;
    TOptional<FVector2D> RegimentStart(FVector2D Position) const;
    bool Paint(battle::TerrainFeature Feature, FVector2D A, FVector2D B);
    bool Erase(FVector2D Position);
    bool MoveRegiment(int32 Slot, FVector2D Position);

private:
    struct FRegimentEdit
    {
        int32 Slot;
        std::optional<float> BeforeX;
        std::optional<float> BeforeY;
        float AfterX;
        float AfterY;
    };

    void RememberTerrain(FVector2D HalfSize);

    FMissionPreset& Draft;
    const uint64* Revision;
    uint64 SeenRevision;
    FGuid SeenId;
    FGuid SeenCopyId;
    FVector2D EditedHalfSize = FVector2D::ZeroVector;
    TOptional<FRegimentEdit> LastMove;
    TArray<battle::Obstacle> TerrainBefore;
    TOptional<TArray<battle::Obstacle>> TerrainAfter;
};
