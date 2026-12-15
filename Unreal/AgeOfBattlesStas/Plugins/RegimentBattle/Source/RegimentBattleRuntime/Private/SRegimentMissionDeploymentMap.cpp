#include "SRegimentMissionDeploymentMap.h"

#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "RegimentStaffMap"

namespace
{
const FLinearColor Blue(0.20f, 0.68f, 1.0f);
const FLinearColor Orange(1.f, 0.51f, 0.20f);
const FLinearColor Gold(1.f, 0.79f, 0.29f);
const FLinearColor Moved(0.76f, 0.74f, 0.71f);

FLinearColor TerrainColor(battle::TerrainFeature Feature)
{
    using enum battle::TerrainFeature;
    switch (Feature)
    {
        case River: return {0.12f, 0.30f, 0.47f};
        case Bridge:
        case Ford: return {0.38f, 0.55f, 0.62f};
        case Road: return {0.47f, 0.42f, 0.30f};
        case PloughedField: return {0.36f, 0.27f, 0.17f};
        case Forest: return {0.11f, 0.28f, 0.19f};
        case Marsh: return {0.18f, 0.31f, 0.29f};
        case RedoubtRamp: return {0.34f, 0.23f, 0.15f};
        case RedoubtBank: case RedoubtFrontBank: return {0.52f, 0.36f, 0.21f};
        case RedoubtInterior: return {0.44f, 0.31f, 0.18f};
        default: return {0.49f, 0.48f, 0.46f};
    }
}

class SMissionDeploymentMap : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SMissionDeploymentMap) : _View(EMissionMapView::Authoring) {}
        SLATE_ARGUMENT(const TOptional<FMissionAuthoringPreview>*, Preview)
        SLATE_ARGUMENT(EMissionMapView, View)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        Preview = Args._Preview;
        View = Args._View;
        SetClipping(EWidgetClipping::ClipToBounds);
    }

    int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
        FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle&, bool) const override
    {
        if (!Preview || !Preview->IsSet())
            return Layer;
        const auto& Plan = Preview->GetValue();
        const FVector2D Area = Geometry.GetLocalSize();
        const FVector2D FieldSize(Plan.Field.width_m, Plan.Field.height_m);
        const double Meter = FMath::Min((Area.X - 24) / FieldSize.X, (Area.Y - 24) / FieldSize.Y);
        if (Meter <= 0)
            return Layer;

        const double YSign = Plan.bPositiveYDown ? 1. : -1.;
        const auto Project = [&Area, Meter, YSign](double X, double Y)
        {
            return Area * .5 + FVector2D(X, YSign * Y) * Meter;
        };
        const auto Box = [&](FVector2D Point, FVector2D Size, FLinearColor Color, int32 Offset = 0)
        {
            FSlateDrawElement::MakeBox(Elements, Layer + Offset,
                Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Point)),
                FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, Color);
        };
        const auto Line = [&](const TArray<FVector2D>& Points, FLinearColor Color, int32 Offset, float Thickness)
        {
            FSlateDrawElement::MakeLines(Elements, Layer + Offset, Geometry.ToPaintGeometry(),
                Points, ESlateDrawEffect::None, Color, true, Thickness);
        };
        const auto Ellipse = [&](battle::Vec3 Center, float Rx, float Ry)
        {
            TArray<FVector2D> Curve;
            for (int32 Index = 0; Index <= 64; ++Index)
            {
                const double Angle = UE_TWO_PI * Index / 64.0;
                Curve.Add(Project(Center.x + Rx * FMath::Cos(Angle), Center.y + Ry * FMath::Sin(Angle)));
            }
            Line(Curve, Gold, 3, 2.f);
        };
        const double HalfX = FieldSize.X * .5, HalfY = FieldSize.Y * .5;
        const FLinearColor Meadow(.20f, .26f, .19f);
        Box(Project(-HalfX, -YSign * HalfY), FieldSize * Meter, Meadow);
        if (Plan.Hill)
        {
            // Sample the same surface elevation used by uphill movement and crest control.
            constexpr int32 Columns = 28, Rows = 20;
            const FVector2D Step(FieldSize.X / Columns, FieldSize.Y / Rows);
            for (int32 Row = 0; Row < Rows; ++Row)
                for (int32 Column = 0; Column < Columns; ++Column)
                {
                    const double X = -HalfX + Step.X * Column;
                    const double Y = YSign * (Step.Y * Row - HalfY);
                    const float Height = battle::HillHeight(*Plan.Hill,
                        {float(X + Step.X * .5), float(Y + YSign * Step.Y * .5), 0.f});
                    const float Ratio = FMath::Min(FMath::Abs(Height) / Plan.Hill->height_m, 1.f);
                    const FLinearColor Shade = Height < 0.f ? FLinearColor(.09f, .13f, .12f) :
                        FLinearColor(.55f, .52f, .34f);
                    Box(Project(X, Y), Step * Meter, FMath::Lerp(Meadow, Shade, Ratio), 1);
                }
        }
        for (const auto& Feature : Plan.Terrain)
            Box(Project(Feature.min_x, Plan.bPositiveYDown ? Feature.min_y : Feature.max_y),
                FVector2D(Feature.max_x - Feature.min_x, Feature.max_y - Feature.min_y) * Meter,
                TerrainColor(Feature.feature), 2);
        if (Plan.Crest)
            Ellipse(Plan.Crest->center, Plan.Crest->radius_x_m, Plan.Crest->radius_y_m);
        else if (Plan.Objective)
            Ellipse(Plan.Objective->center, Plan.Objective->radius_m, Plan.Objective->radius_m);

        if (View == EMissionMapView::Terrain)
            return Layer + 3;

        const auto Footprint = [&](const battle::Pose& Pose, battle::FormationFootprint Size)
        {
            const auto Front = battle::Forward(Pose.yaw) * (Size.depth_m * .5f);
            const battle::Vec3 Left{-FMath::Sin(Pose.yaw) * (Size.width_m * .5f),
                FMath::Cos(Pose.yaw) * (Size.width_m * .5f), 0.f};
            const auto A = Pose.position + Front + Left, B = Pose.position + Front - Left;
            const auto C = Pose.position - Front - Left, D = Pose.position - Front + Left;
            return TArray<FVector2D>{Project(A.x, A.y), Project(B.x, B.y), Project(C.x, C.y),
                Project(D.x, D.y), Project(A.x, A.y)};
        };
        for (const auto& Spawn : Plan.Spawns)
        {
            const bool bIndividual = Spawn.IndividualSlot != INDEX_NONE;
            const bool bBlue = (bIndividual ? Spawn.Team : MissionTeam(Spawn.Slot)) == 0;
            const FLinearColor Color = bBlue ? Blue : Orange;
            const auto& From = Spawn.Requested.position;
            const auto& To = Spawn.Actual.position;
            const auto Pixel = Project(To.x, To.y);
            if (View == EMissionMapView::Authoring && (From != To || Spawn.Requested.yaw != Spawn.Actual.yaw))
            {
                Line(Footprint(Spawn.Requested, Spawn.Size), Moved, 4, 1.f);
                Line({Project(From.x, From.y), Pixel}, Moved, 4, 1.f);
            }
            if (bIndividual)
            {
                constexpr double Marker = 5.0;
                Line({Pixel + FVector2D(0, -Marker), Pixel + FVector2D(Marker, 0),
                      Pixel + FVector2D(0, Marker), Pixel + FVector2D(-Marker, 0),
                      Pixel + FVector2D(0, -Marker)}, Color, 5, 2.f);
            }
            else
            {
                Line(Footprint(Spawn.Actual, Spawn.Size), Color, 5, 2.f);
                const auto Forward = Spawn.Actual.position + battle::Forward(Spawn.Actual.yaw) * (Spawn.Size.depth_m * .5f + 3.f);
                Line({Pixel, Project(Forward.x, Forward.y)}, Color, 5, 1.4f);
            }
            if (View != EMissionMapView::Authoring)
                continue;
            const FString Number = bIndividual ? FString::Printf(TEXT("П%d"), Spawn.IndividualSlot + 1)
                : FString::Printf(TEXT("%d"), MissionTeamSlot(Spawn.Slot) + 1);
            FSlateDrawElement::MakeText(Elements, Layer + 6,
                Geometry.ToPaintGeometry(FVector2D(24, 16), FSlateLayoutTransform(Pixel + (bIndividual
                    ? FVector2D(7, -8) : FVector2D(-4, -9)))),
                Number, FCoreStyle::GetDefaultFontStyle("Bold", 10), ESlateDrawEffect::None, FLinearColor::White);
        }
        return Layer + 6;
    }

private:
    const TOptional<FMissionAuthoringPreview>* Preview = nullptr;
    EMissionMapView View = EMissionMapView::Authoring;
};

}

TSharedRef<SWidget> MakeMissionDeploymentMap(const TOptional<FMissionAuthoringPreview>* Preview,
    EMissionMapView View)
{
    return SNew(SMissionDeploymentMap).Preview(Preview).View(View);
}

namespace RegimentStaffMap
{
FVector2D HalfSize(const FMissionPreset& Draft)
{
    return {Draft.Field.HalfWidth(), Draft.Field.HalfHeight()};
}

bool IsFinite(FVector2D Position)
{
    return FMath::IsFinite(Position.X) && FMath::IsFinite(Position.Y);
}

bool IsBrush(battle::TerrainFeature Feature)
{
    using enum battle::TerrainFeature;
    return Feature == Forest || Feature == PloughedField || Feature == Marsh || Feature == Road;
}

FVector2D ClampPosition(FVector2D Position, FVector2D Half)
{
    return {FMath::Clamp(Position.X, -Half.X, Half.X), FMath::Clamp(Position.Y, -Half.Y, Half.Y)};
}
}

FStaffMapEdits::FStaffMapEdits(FMissionPreset& InDraft, const uint64* InRevision)
    : Draft(InDraft), Revision(InRevision), SeenRevision(Revision ? *Revision : 0),
      SeenId(Draft.Id), SeenCopyId(Draft.EditableCopyId)
{
}

bool FStaffMapEdits::IsCurrent() const
{
    return (!Revision || *Revision == SeenRevision) && Draft.Id == SeenId && Draft.EditableCopyId == SeenCopyId;
}

bool FStaffMapEdits::SyncDraft()
{
    if (IsCurrent())
        return false;
    SeenRevision = Revision ? *Revision : 0;
    SeenId = Draft.Id;
    SeenCopyId = Draft.EditableCopyId;
    LastMove.Reset();
    TerrainBefore.Reset();
    TerrainAfter.Reset();
    return true;
}

bool FStaffMapEdits::CanUndo() const
{
    if (!IsCurrent() || Draft.IsReadOnly() || EditedHalfSize != RegimentStaffMap::HalfSize(Draft))
        return false;
    if (LastMove)
    {
        const auto& Entry = Draft.Roster[LastMove->Slot];
        return Entry.bEnabled && Entry.StartX == LastMove->AfterX && Entry.StartY == LastMove->AfterY;
    }
    return TerrainAfter && Draft.PaintedTerrain == *TerrainAfter;
}

bool FStaffMapEdits::Undo()
{
    SyncDraft();
    if (!CanUndo())
        return false;
    if (LastMove)
    {
        auto& Entry = Draft.Roster[LastMove->Slot];
        Entry.StartX = LastMove->BeforeX;
        Entry.StartY = LastMove->BeforeY;
        LastMove.Reset();
    }
    else
    {
        Draft.PaintedTerrain = MoveTemp(TerrainBefore);
        TerrainAfter.Reset();
    }
    return true;
}

TOptional<battle::Obstacle> FStaffMapEdits::BrushArea(battle::TerrainFeature Feature, FVector2D A, FVector2D B) const
{
    using namespace RegimentStaffMap;
    const FVector2D Half = HalfSize(Draft);
    if (!IsBrush(Feature) || !IsFinite(A) || !IsFinite(B) || !IsFinite(Half) || Half.X <= 0 || Half.Y <= 0)
        return {};
    A = ClampPosition(A, Half);
    B = ClampPosition(B, Half);
    const battle::Obstacle Area{float(FMath::Min(A.X, B.X)), float(FMath::Min(A.Y, B.Y)),
        float(FMath::Max(A.X, B.X)), float(FMath::Max(A.Y, B.Y)), false, Feature};
    if (Area.max_x - Area.min_x < MissionMinPaintedAreaSize || Area.max_y - Area.min_y < MissionMinPaintedAreaSize)
        return {};
    return Area;
}

int32 FStaffMapEdits::PaintedAreaAt(FVector2D Position) const
{
    if (!RegimentStaffMap::IsFinite(Position))
        return INDEX_NONE;
    return Draft.PaintedTerrain.FindLastByPredicate([Position](const battle::Obstacle& Area)
    {
        return Position.X >= Area.min_x && Position.X <= Area.max_x &&
            Position.Y >= Area.min_y && Position.Y <= Area.max_y;
    });
}

TOptional<FVector2D> FStaffMapEdits::RegimentStart(FVector2D Position) const
{
    using namespace RegimentStaffMap;
    const FVector2D Half = HalfSize(Draft) - FVector2D(MissionStartInset, MissionStartInset);
    if (!IsFinite(Position) || !IsFinite(Half) || Half.X <= 0 || Half.Y <= 0)
        return {};
    return ClampPosition(Position, Half);
}

void FStaffMapEdits::RememberTerrain(FVector2D Half)
{
    EditedHalfSize = Half;
    LastMove.Reset();
    TerrainBefore = Draft.PaintedTerrain;
}

bool FStaffMapEdits::Paint(battle::TerrainFeature Feature, FVector2D A, FVector2D B)
{
    SyncDraft();
    if (Draft.IsReadOnly() || Draft.PaintedTerrain.Num() >= MissionMaxPaintedAreas)
        return false;
    const auto Area = BrushArea(Feature, A, B);
    if (!Area)
        return false;
    RememberTerrain(RegimentStaffMap::HalfSize(Draft));
    Draft.PaintedTerrain.Add(*Area);
    TerrainAfter = Draft.PaintedTerrain;
    return true;
}

bool FStaffMapEdits::Erase(FVector2D Position)
{
    SyncDraft();
    if (Draft.IsReadOnly())
        return false;
    const int32 Index = PaintedAreaAt(Position);
    if (Index == INDEX_NONE)
        return false;
    RememberTerrain(RegimentStaffMap::HalfSize(Draft));
    Draft.PaintedTerrain.RemoveAt(Index);
    TerrainAfter = Draft.PaintedTerrain;
    return true;
}

bool FStaffMapEdits::MoveRegiment(int32 Slot, FVector2D Position)
{
    SyncDraft();
    if (Draft.IsReadOnly() || Slot < 0 || Slot >= MissionRosterCapacity || !Draft.Roster[Slot].bEnabled)
        return false;
    const auto Start = RegimentStart(Position);
    if (!Start)
        return false;
    auto& Entry = Draft.Roster[Slot];
    if (Entry.StartX == float(Start->X) && Entry.StartY == float(Start->Y))
        return false;
    EditedHalfSize = RegimentStaffMap::HalfSize(Draft);
    TerrainBefore.Reset();
    TerrainAfter.Reset();
    LastMove = FRegimentEdit{Slot, Entry.StartX, Entry.StartY, float(Start->X), float(Start->Y)};
    Entry.StartX = LastMove->AfterX;
    Entry.StartY = LastMove->AfterY;
    return true;
}

namespace RegimentStaffMap
{
const FLinearColor Panel(.025f, .046f, .071f);
const FLinearColor Well(.038f, .069f, .092f);
const FLinearColor Ink(.83f, .85f, .81f);
const FLinearColor MutedInk(.59f, .66f, .67f);
const FLinearColor Brass(.73f, .52f, .27f);
const FLinearColor PaleBrass(.95f, .76f, .43f);
const FLinearColor Azure(.29f, .73f, .95f);
const FLinearColor Scarlet(.96f, .53f, .34f);
const FLinearColor Meadow(.15f, .22f, .19f);

enum class ETool : uint8 { Move, Forest, Field, Marsh, Road, Erase };

battle::TerrainFeature BrushFeature(ETool Tool)
{
    using enum battle::TerrainFeature;
    switch (Tool)
    {
        case ETool::Forest: return Forest;
        case ETool::Field: return PloughedField;
        case ETool::Marsh: return Marsh;
        case ETool::Road: return Road;
        default: return Barrier;
    }
}

struct FProjection
{
    FVector2D Center;
    FVector2D Half;
    double PixelsPerMeter = 0;
    double YSign = -1.;

    static FProjection Make(const FGeometry& Geometry, const FMissionPreset& Draft, const FMissionAuthoringPreview* Plan)
    {
        const auto Area = Geometry.GetLocalSize();
        const auto Half = HalfSize(Draft);
        const double YSign = Plan && Plan->bPositiveYDown ? 1. : -1.;
        if (!IsFinite(Half) || Half.X <= 0 || Half.Y <= 0)
            return {Area * .5, Half, 0, YSign};
        return {Area * .5, Half, FMath::Max(0.0, FMath::Min((Area.X - 74.0) / (2 * Half.X),
            (Area.Y - 49.0) / (2 * Half.Y))), YSign};
    }

    double TopY() const { return -YSign * Half.Y; }
    FVector2D At(double X, double Y) const { return Center + FVector2D(X, YSign * Y) * PixelsPerMeter; }
    FVector2D At(FVector2D Position) const { return At(Position.X, Position.Y); }

    TOptional<FVector2D> Read(const FGeometry& Geometry, FVector2D Absolute) const
    {
        if (PixelsPerMeter <= 0)
            return {};
        const FVector2D Relative = (Geometry.AbsoluteToLocal(Absolute) - Center) / PixelsPerMeter;
        return IsFinite(Relative) ? TOptional<FVector2D>(FVector2D(Relative.X, YSign * Relative.Y)) : TOptional<FVector2D>();
    }

    bool Contains(FVector2D Position) const { return FMath::Abs(Position.X) <= Half.X && FMath::Abs(Position.Y) <= Half.Y; }
};

struct FMapDraw
{
    const FGeometry& Geometry;
    FSlateWindowElementList& Elements;
    int32 Layer;

    void Box(FVector2D Position, FVector2D Size, FLinearColor Color, int32 Order) const
    {
        if (Size.X <= 0 || Size.Y <= 0)
            return;
        FSlateDrawElement::MakeBox(Elements, Layer + Order, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Position)),
            FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, Color);
    }

    void Line(TArray<FVector2D> Points, FLinearColor Color, int32 Order, float Thickness = 1.f) const
    {
        FSlateDrawElement::MakeLines(Elements, Layer + Order, Geometry.ToPaintGeometry(), MoveTemp(Points),
            ESlateDrawEffect::None, Color, true, Thickness);
    }

    void Frame(FVector2D A, FVector2D B, FLinearColor Color, int32 Order, float Thickness = 1.f) const
    {
        Line({A, {B.X, A.Y}, B, {A.X, B.Y}, A}, Color, Order, Thickness);
    }

    void Text(FVector2D Position, const FString& Text, int32 FontSize, FLinearColor Color, int32 Order) const
    {
        FSlateDrawElement::MakeText(Elements, Layer + Order,
            Geometry.ToPaintGeometry(FVector2D(FontSize * Text.Len(), FontSize + 4), FSlateLayoutTransform(Position)),
            Text, FCoreStyle::GetDefaultFontStyle("Bold", FontSize), ESlateDrawEffect::None, Color);
    }
};

struct FDrag
{
    FVector2D Anchor;
    FVector2D Half;
    FVector2D ScreenAnchor;
    FVector2D Offset = FVector2D::ZeroVector;
    int32 Slot = INDEX_NONE;
    std::optional<float> OriginalX;
    std::optional<float> OriginalY;
};

struct FMapUnit
{
    int32 Slot = INDEX_NONE;
    int32 Team = 0;
    int32 Individual = INDEX_NONE;
    battle::Pose Requested;
    battle::Pose Actual;
    battle::FormationFootprint Size;
};

class SStaffMapCanvas : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SStaffMapCanvas) {}
        SLATE_ARGUMENT(FMissionPreset*, Draft)
        SLATE_ARGUMENT(const TOptional<FMissionAuthoringPreview>*, Preview)
        SLATE_ARGUMENT(const uint64*, Revision)
        SLATE_EVENT(FSimpleDelegate, OnChanged)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        Draft = Args._Draft;
        Preview = Args._Preview;
        Edits = MakeUnique<FStaffMapEdits>(*Draft, Args._Revision);
        OnChanged = Args._OnChanged;
        SetClipping(EWidgetClipping::ClipToBounds);
    }

    ETool GetTool() const { return Tool; }
    bool CanUndo() const { return Edits->CanUndo(); }
    bool IsDragging() const { return Drag && DragIsCurrent(); }

    void PickTool(ETool Choice)
    {
        SyncDraft();
        CancelDrag();
        Tool = Choice;
        Notice = FText::GetEmpty();
        Invalidate(EInvalidateWidgetReason::Paint);
    }

    FReply Undo()
    {
        SyncDraft();
        CancelDrag();
        if (Edits->Undo())
        {
            Notice = LOCTEXT("UndoDone", "Последняя правка отменена.");
            Changed();
        }
        return FReply::Handled().ReleaseMouseCapture();
    }

    FReply Cancel()
    {
        CancelDrag();
        return FReply::Handled().ReleaseMouseCapture();
    }

    FText ToolHint() const
    {
        if (Draft->IsReadOnly())
            return LOCTEXT("ReadOnlyHint", "Этот сценарий доступен для просмотра.");
        switch (Tool)
        {
            case ETool::Move: return LOCTEXT("MoveHint", "Перетащите знак полка, чтобы задать его старт. Стрелка отмечает фронт.");
            case ETool::Erase: return LOCTEXT("EraseHint", "Щёлкните по нанесённому участку. При наложении стирается верхний.");
            case ETool::Forest: return LOCTEXT("ForestHint", "Протяните прямоугольник леса. Лес ограничивает движение.");
            case ETool::Field: return LOCTEXT("FieldHint", "Протяните прямоугольник пашни. Она замедляет движение.");
            case ETool::Marsh: return LOCTEXT("MarshHint", "Протяните прямоугольник болота. Оно препятствует движению.");
            case ETool::Road: return LOCTEXT("RoadHint", "Протяните дорогу. Она ускоряет движение по проходимой местности.");
        }
        return FText::GetEmpty();
    }

    FText Coordinates() const
    {
        auto Point = Edits->IsCurrent() ? Pointer : TOptional<FVector2D>();
        if (Point && IsDragging() && Drag->Slot != INDEX_NONE)
            Point = Edits->RegimentStart(*Point + Drag->Offset);
        return Point ? FText::AsCultureInvariant(FString::Printf(TEXT("X  %+.1f м     Y  %+.1f м"), Point->X, Point->Y))
            : LOCTEXT("BlankCoordinates", "X  —     Y  —");
    }

    FText SelectionLabel() const
    {
        if (!Edits->IsCurrent() || Selected == INDEX_NONE)
            return FText::GetEmpty();
        return FText::Format(MissionTeam(Selected) == 0 ? LOCTEXT("SelectedBlue", "Синие · полк {0}") :
            LOCTEXT("SelectedOrange", "Оранжевые · полк {0}"), MissionTeamSlot(Selected) + 1);
    }

    FText Feedback() const
    {
        const auto* Plan = GetPlan();
        FText CurrentNotice = Edits->IsCurrent() ? Notice : FText::GetEmpty();
        if (IsDragging() && Drag->Slot == INDEX_NONE && Pointer)
            if (const auto Area = Edits->BrushArea(BrushFeature(Tool), Drag->Anchor, *Pointer))
                CurrentNotice = TerrainOverlapText(*Area);
        if (!Plan)
        {
            const auto Error = LOCTEXT("MissingPreview", "Превью недоступно. Проверьте состав и параметры поля.");
            if (!CurrentNotice.IsEmpty())
                return FText::Format(LOCTEXT("NoticeAndError", "{0}\n{1}"), CurrentNotice, Error);
            return Error;
        }
        if (!CurrentNotice.IsEmpty())
            return CurrentNotice;
        if (Edits->IsCurrent() && Selected != INDEX_NONE)
            for (const auto& Finding : Plan->Diagnostics)
                if (Finding.Slot == Selected)
                    return Finding.Message;
        if (!Plan->Diagnostics.IsEmpty())
            return Plan->Diagnostics[0].Message;
        return FText::GetEmpty();
    }

    bool SupportsKeyboardFocus() const override { return true; }
    FVector2D ComputeDesiredSize(float) const override { return {850, 335}; }
    int32 OnPaint(const FPaintArgs&, const FGeometry&, const FSlateRect&, FSlateWindowElementList&,
        int32, const FWidgetStyle&, bool) const override;

    FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override
    {
        SyncDraft();
        if (Event.GetEffectingButton() == EKeys::RightMouseButton && IsDragging())
            return Cancel();
        if (Event.GetEffectingButton() != EKeys::LeftMouseButton || Draft->IsReadOnly())
            return FReply::Unhandled();
        const auto Projection = FProjection::Make(Geometry, *Draft, GetPlan());
        const auto Point = Projection.Read(Geometry, Event.GetScreenSpacePosition());
        if (!Point || !Projection.Contains(*Point))
            return FReply::Unhandled();
        Pointer = Point;
        Notice = FText::GetEmpty();
        FReply Reply = FReply::Handled().SetUserFocus(SharedThis(this), EFocusCause::Mouse);
        if (Tool == ETool::Erase)
        {
            if (Edits->Erase(*Point))
                Changed();
            else
                SetNotice(LOCTEXT("NoErasableArea", "Под указателем нет нанесённого участка."));
            return Reply;
        }

        FDrag Pending;
        Pending.Anchor = *Point;
        Pending.Half = Projection.Half;
        Pending.ScreenAnchor = Event.GetScreenSpacePosition();
        if (Tool == ETool::Move)
        {
            const auto Hit = HitRegiment(Projection, *Point);
            Selected = Hit ? Hit->Slot : INDEX_NONE;
            Invalidate(EInvalidateWidgetReason::Paint);
            if (!Hit)
                return Reply;
            Pending.Slot = Hit->Slot;
            const FVector2D Actual(Hit->Actual.position.x, Hit->Actual.position.y);
            Pending.Offset = Actual - *Point;
            Pending.OriginalX = Draft->Roster[Hit->Slot].StartX;
            Pending.OriginalY = Draft->Roster[Hit->Slot].StartY;
        }
        else if (Draft->PaintedTerrain.Num() >= MissionMaxPaintedAreas)
        {
            SetNotice(LOCTEXT("AreaLimit", "Достигнут предел участков. Сотрите один, чтобы добавить новый."));
            return Reply;
        }
        Drag = Pending;
        Invalidate(EInvalidateWidgetReason::Paint);
        return Reply.CaptureMouse(SharedThis(this));
    }

    FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override
    {
        SyncDraft();
        if (Drag && !DragIsCurrent())
            return Cancel();
        const auto Projection = FProjection::Make(Geometry, *Draft, GetPlan());
        Pointer = Projection.Read(Geometry, Event.GetScreenSpacePosition());
        if (Pointer && !Drag && !Projection.Contains(*Pointer))
            Pointer.Reset();
        Invalidate(EInvalidateWidgetReason::Paint);
        return Drag ? FReply::Handled()
            : HasMouseCapture() ? FReply::Handled().ReleaseMouseCapture() : FReply::Unhandled();
    }

    FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override
    {
        SyncDraft();
        if (Event.GetEffectingButton() != EKeys::LeftMouseButton || !HasMouseCapture())
            return FReply::Unhandled();
        const auto Projection = FProjection::Make(Geometry, *Draft, GetPlan());
        const auto Point = Projection.Read(Geometry, Event.GetScreenSpacePosition());
        if (Point && IsDragging())
        {
            const auto Pending = *Drag;
            CancelDrag();
            if (Pending.Slot != INDEX_NONE)
            {
                if (FVector2D::DistSquared(Pending.ScreenAnchor, Event.GetScreenSpacePosition()) >= 9.0 &&
                    Edits->MoveRegiment(Pending.Slot, *Point + Pending.Offset))
                    Changed();
            }
            else
            {
                const auto Feature = BrushFeature(Tool);
                const auto Area = Edits->BrushArea(Feature, Pending.Anchor, *Point);
                if (!Area)
                    SetNotice(LOCTEXT("SmallArea", "Участок должен занимать не менее 2 × 2 м в пределах поля."));
                else
                {
                    Notice = TerrainOverlapText(*Area);
                    if (Edits->Paint(Feature, Pending.Anchor, *Point))
                        Changed();
                }
            }
        }
        CancelDrag();
        return FReply::Handled().ReleaseMouseCapture();
    }

    FReply OnKeyDown(const FGeometry&, const FKeyEvent& Event) override
    {
        SyncDraft();
        if (Event.GetKey() == EKeys::Escape && HasMouseCapture())
            return Cancel();
        if (Event.IsControlDown() && Event.GetKey() == EKeys::Z && Pointer && Edits->CanUndo())
            return Undo();
        return FReply::Unhandled();
    }

    void OnMouseCaptureLost(const FCaptureLostEvent&) override { CancelDrag(); }
    void OnMouseLeave(const FPointerEvent& Event) override
    {
        SLeafWidget::OnMouseLeave(Event);
        if (!Drag)
        {
            Pointer.Reset();
            Invalidate(EInvalidateWidgetReason::Paint);
        }
    }

    FCursorReply OnCursorQuery(const FGeometry&, const FPointerEvent&) const override
    {
        if (Draft->IsReadOnly() || !Pointer)
            return FCursorReply::Unhandled();
        return FCursorReply::Cursor(Tool == ETool::Move ? EMouseCursor::CardinalCross : EMouseCursor::Crosshairs);
    }

private:
    const FMissionAuthoringPreview* GetPlan() const
    {
        return Preview && *Preview ? &Preview->GetValue() : nullptr;
    }

    bool DragIsCurrent() const
    {
        if (!Edits->IsCurrent() || Draft->IsReadOnly() || Drag->Half != HalfSize(*Draft))
            return false;
        if (Drag->Slot == INDEX_NONE)
            return true;
        const auto& Entry = Draft->Roster[Drag->Slot];
        return Entry.bEnabled && Entry.StartX == Drag->OriginalX && Entry.StartY == Drag->OriginalY;
    }

    void SyncDraft()
    {
        if (Edits->SyncDraft())
        {
            Selected = INDEX_NONE;
            Pointer.Reset();
            Notice = FText::GetEmpty();
            CancelDrag();
        }
    }

    void CancelDrag()
    {
        if (Drag)
        {
            Drag.Reset();
            Invalidate(EInvalidateWidgetReason::Paint);
        }
    }

    void Changed()
    {
        OnChanged.ExecuteIfBound();
        Invalidate(EInvalidateWidgetReason::Paint);
    }

    void SetNotice(const FText& Text)
    {
        Notice = Text;
        Invalidate(EInvalidateWidgetReason::Paint);
    }

    TArray<FMapUnit, TInlineAllocator<MissionRosterCapacity>> Units() const;
    TOptional<FMapUnit> HitRegiment(const FProjection& Projection, FVector2D Point) const;
    FText TerrainOverlapText(const battle::Obstacle& Area) const;
    void PaintSurface(const FMapDraw& Draw, const FProjection& Projection) const;
    void PaintUnits(const FMapDraw& Draw, const FProjection& Projection) const;

    FMissionPreset* Draft = nullptr;
    const TOptional<FMissionAuthoringPreview>* Preview = nullptr;
    TUniquePtr<FStaffMapEdits> Edits;
    FSimpleDelegate OnChanged;
    ETool Tool = ETool::Move;
    int32 Selected = INDEX_NONE;
    TOptional<FDrag> Drag;
    TOptional<FVector2D> Pointer;
    FText Notice;
};

TArray<FMapUnit, TInlineAllocator<MissionRosterCapacity>> SStaffMapCanvas::Units() const
{
    TArray<FMapUnit, TInlineAllocator<MissionRosterCapacity>> Result;
    if (const auto* Plan = GetPlan())
    {
        for (const auto& Spawn : Plan->Spawns)
        {
            const int32 Team = Spawn.IndividualSlot == INDEX_NONE ? MissionTeam(Spawn.Slot) : Spawn.Team;
            Result.Add({Spawn.Slot, Team, Spawn.IndividualSlot, Spawn.Requested, Spawn.Actual, Spawn.Size});
        }
    }
    else
    {
        for (int32 Slot = 0; Slot < MissionRosterExtent(Draft->Roster); ++Slot)
        {
            const auto& Entry = Draft->Roster[Slot];
            if (!Entry.bEnabled)
                continue;
            const auto Position = MissionStartingPosition(Slot, Entry, Draft->Field);
            if (!IsFinite({Position.x, Position.y}))
                continue;
            const int32 Team = MissionTeam(Slot);
            const battle::Pose Pose{Position, Team == 0 ? 0.f : UE_PI};
            Result.Add({Slot, Team, INDEX_NONE, Pose, Pose, {8.f, 4.f}});
        }
    }
    return Result;
}

TOptional<FMapUnit> SStaffMapCanvas::HitRegiment(const FProjection& Projection, FVector2D Point) const
{
    TOptional<FMapUnit> Hit;
    double Closest = TNumericLimits<double>::Max();
    for (const auto& Unit : Units())
    {
        if (Unit.Individual != INDEX_NONE || Unit.Slot < 0 || Unit.Slot >= MissionRosterCapacity ||
            !Draft->Roster[Unit.Slot].bEnabled)
            continue;
        const auto& Pose = Unit.Actual;
        const FVector2D Offset = Point - FVector2D(Pose.position.x, Pose.position.y);
        const FVector2D Front(FMath::Cos(Pose.yaw), FMath::Sin(Pose.yaw));
        const FVector2D Side(-Front.Y, Front.X);
        const double Slop = 10.0 / Projection.PixelsPerMeter;
        const double Distance = Offset.SizeSquared();
        if (Distance >= Closest || FMath::Abs(Offset | Front) > FMath::Max(Slop, Unit.Size.depth_m * .5 + Slop * .3) ||
            FMath::Abs(Offset | Side) > FMath::Max(Slop, Unit.Size.width_m * .5 + Slop * .3))
            continue;
        Closest = Distance;
        Hit = Unit;
    }
    return Hit;
}

FLinearColor MapTerrainColor(battle::TerrainFeature Feature)
{
    using enum battle::TerrainFeature;
    switch (Feature)
    {
        case Forest: return {.12f, .29f, .17f};
        case PloughedField: return {.41f, .30f, .18f};
        case Marsh: return {.17f, .36f, .33f};
        case Road: return {.53f, .46f, .32f};
        default: return TerrainColor(Feature);
    }
}

FText SStaffMapCanvas::TerrainOverlapText(const battle::Obstacle& Area) const
{
    const auto Overlaps = [&](const battle::Obstacle& Other)
    {
        return Area.min_x < Other.max_x && Area.max_x > Other.min_x &&
            Area.min_y < Other.max_y && Area.max_y > Other.min_y;
    };
    bool bAny = false;
    bool bBlocking = battle::TerrainBlocksMovement(Area);
    const auto Inspect = [&](const auto& Terrain)
    {
        for (const auto& Other : Terrain)
            if (Overlaps(Other))
            {
                bAny = true;
                bBlocking |= battle::TerrainBlocksMovement(Other);
            }
    };
    Inspect(Draft->PaintedTerrain);
    if (const auto* Plan = GetPlan())
        Inspect(Plan->Terrain);
    else
        Inspect(battle::MarchTerrainAreas(Draft->Terrain, Draft->Field));

    if (!bAny)
        return FText::GetEmpty();
    return bBlocking
        ? LOCTEXT("BlockedTerrainOverlap", "Участки перекрываются. Преграда сохраняется под дорогой и пашней.")
        : LOCTEXT("TerrainOverlap", "Участки перекрываются. Действуют правила каждой местности.");
}

void DrawTerrainPatch(const FMapDraw& Draw, const FProjection& Projection, const battle::Obstacle& Area,
    bool bAuthored, bool bHighlighted = false)
{
    const FVector2D Min = ClampPosition({Area.min_x, Area.min_y}, Projection.Half);
    const FVector2D Max = ClampPosition({Area.max_x, Area.max_y}, Projection.Half);
    const bool bPositiveYDown = Projection.YSign > 0.;
    const auto A = Projection.At(Min.X, bPositiveYDown ? Min.Y : Max.Y);
    const auto B = Projection.At(Max.X, bPositiveYDown ? Max.Y : Min.Y);
    const FVector2D Size = B - A;
    if (!IsFinite(Size) || Size.X <= 0 || Size.Y <= 0)
        return;
    using enum battle::TerrainFeature;
    const bool bBlockingPatch = Area.feature == Forest || Area.feature == Marsh;
    const FLinearColor Fill = MapTerrainColor(Area.feature);
    Draw.Box(A, Size, Fill, 2);
    if (bHighlighted)
        Draw.Frame(A, B, PaleBrass, 11, 2.f);
    else if (bBlockingPatch)
        Draw.Frame(A, B, Area.feature == Forest ? FLinearColor(.51f, .74f, .44f) : FLinearColor(.45f, .76f, .70f),
            6, 1.4f);
    else if (bAuthored)
        Draw.Frame(A, B, FMath::Lerp(Fill, PaleBrass, .36f), 5);

    if (Size.X < 9 || Size.Y < 7)
        return;
    const auto Stroke = FMath::Lerp(Fill, FLinearColor(.71f, .74f, .57f), bBlockingPatch ? .48f : .22f);
    const int32 PatternLayer = bBlockingPatch ? 6 : 3;
    if (Area.feature == Forest)
    {
        const double StepX = FMath::Max(13.0, Size.X / 14.0);
        const double StepY = FMath::Max(13.0, Size.Y / 10.0);
        for (double Y = A.Y + 6; Y < B.Y - 4; Y += StepY)
            for (double X = A.X + 6 + 4 * (FMath::FloorToInt(Y / 13) % 2); X < B.X - 4; X += StepX)
                Draw.Line({{X - 3, Y + 2}, {X, Y - 3}, {X + 3, Y + 2}}, Stroke, PatternLayer);
    }
    else if (Area.feature == Road || Area.feature == PloughedField || Area.feature == Marsh)
    {
        const bool bVerticalRoad = Area.feature == Road && Size.Y > Size.X;
        if (bVerticalRoad)
        {
            Draw.Line({{A.X + Size.X * .5, A.Y + 3}, {A.X + Size.X * .5, B.Y - 3}}, Stroke, PatternLayer);
            return;
        }
        const double Step = Area.feature == Road ? Size.Y : FMath::Max(7.0, Size.Y / 20.0);
        for (double Y = A.Y + FMath::Min(Step * .5, 6.0); Y < B.Y - 3; Y += Step)
            Draw.Line({{A.X + 3, Y}, {B.X - 3, Y}}, Stroke, PatternLayer);
    }
}

void SStaffMapCanvas::PaintSurface(const FMapDraw& Draw, const FProjection& Projection) const
{
    const FVector2D Half = Projection.Half;
    const double TopY = Projection.TopY();
    const FVector2D TopLeft = Projection.At(-Half.X, TopY);
    const FVector2D BottomRight = Projection.At(Half.X, -TopY);
    Draw.Frame(TopLeft - FVector2D(4, 4), BottomRight + FVector2D(4, 4), Brass.CopyWithNewOpacity(.28f), 0);
    Draw.Box(TopLeft, BottomRight - TopLeft, Meadow, 0);
    const auto* Plan = GetPlan();
    const auto Hill = Plan ? Plan->Hill : battle::MarchHill(Draft->Terrain, Draft->Field);
    if (Hill && Hill->height_m > 0.f)
    {
        constexpr int32 Columns = 38;
        constexpr int32 Rows = 25;
        const FVector2D Step(2 * Half.X / Columns, 2 * Half.Y / Rows);
        for (int32 Row = 0; Row < Rows; ++Row)
            for (int32 Column = 0; Column < Columns; ++Column)
            {
                const double X = -Half.X + Step.X * Column;
                const double Y = TopY + Projection.YSign * Step.Y * Row;
                const float Height = battle::HillHeight(*Hill, {float(X + Step.X * .5), float(Y + Projection.YSign * Step.Y * .5), 0});
                const float Ratio = FMath::Min(FMath::Abs(Height) / Hill->height_m, 1.f);
                const FLinearColor Shade = Height < 0 ? FLinearColor(.075f, .11f, .13f) : FLinearColor(.37f, .37f, .23f);
                Draw.Box(Projection.At(X, Y), Step * Projection.PixelsPerMeter, FMath::Lerp(Meadow, Shade, Ratio), 1);
            }
    }

    if (Plan)
    {
        // The battle appends authored features after the native map. Draw the authored layers once.
        const int32 Authored = Draft->PaintedTerrain.Num();
        const int32 Native = Plan->Terrain.Num() - Authored;
        bool bHasAuthoredSuffix = Native >= 0;
        for (int32 Index = 0; bHasAuthoredSuffix && Index < Authored; ++Index)
            bHasAuthoredSuffix = Plan->Terrain[Native + Index] == Draft->PaintedTerrain[Index];
        const int32 Count = bHasAuthoredSuffix ? Native : Plan->Terrain.Num();
        for (int32 Index = 0; Index < Count; ++Index)
            DrawTerrainPatch(Draw, Projection, Plan->Terrain[Index], false);
    }
    else
        for (const auto& Area : battle::MarchTerrainAreas(Draft->Terrain, Draft->Field))
            DrawTerrainPatch(Draw, Projection, Area, false);

    const int32 Highlight = Edits->IsCurrent() && Tool == ETool::Erase && Pointer
        ? Edits->PaintedAreaAt(*Pointer) : INDEX_NONE;
    for (int32 Index = 0; Index < Draft->PaintedTerrain.Num(); ++Index)
        DrawTerrainPatch(Draw, Projection, Draft->PaintedTerrain[Index], true, Index == Highlight);

    const double DesiredStep = 45.0 / Projection.PixelsPerMeter;
    const double Base = FMath::Pow(10.0, FMath::FloorToDouble(FMath::LogX(10.0, DesiredStep)));
    const double Step = Base * (DesiredStep <= 2 * Base ? 2 : DesiredStep <= 5 * Base ? 5 : 10);
    const FLinearColor Grid(.56f, .64f, .56f, .24f);
    for (double X = FMath::CeilToDouble(-Half.X / Step) * Step; X <= Half.X; X += Step)
    {
        const bool bOrigin = FMath::IsNearlyZero(X);
        const auto Top = Projection.At(X, TopY);
        Draw.Line({Top, Projection.At(X, -TopY)}, bOrigin ? Grid.CopyWithNewOpacity(.46f) : Grid, 4);
        Draw.Text(Top - FVector2D(9, 17), FString::Printf(TEXT("%.0f"), bOrigin ? 0.0 : X), 9, MutedInk, 5);
    }
    for (double Y = FMath::CeilToDouble(-Half.Y / Step) * Step; Y <= Half.Y; Y += Step)
    {
        const bool bOrigin = FMath::IsNearlyZero(Y);
        const auto Left = Projection.At(-Half.X, Y);
        Draw.Line({Left, Projection.At(Half.X, Y)}, bOrigin ? Grid.CopyWithNewOpacity(.46f) : Grid, 4);
        Draw.Text(Left - FVector2D(31, 6), FString::Printf(TEXT("%.0f"), bOrigin ? 0.0 : Y), 9, MutedInk, 5);
    }
    Draw.Frame(TopLeft, BottomRight, Brass, 5, 1.4f);

    if (Plan && (Plan->Crest || Plan->Objective))
    {
        const auto Center = Plan->Crest ? Plan->Crest->center : Plan->Objective->center;
        const float Rx = Plan->Crest ? Plan->Crest->radius_x_m : Plan->Objective->radius_m;
        const float Ry = Plan->Crest ? Plan->Crest->radius_y_m : Plan->Objective->radius_m;
        TArray<FVector2D> Curve;
        Curve.Reserve(49);
        for (int32 Index = 0; Index <= 48; ++Index)
        {
            const double Angle = UE_TWO_PI * Index / 48.0;
            Curve.Add(Projection.At(Center.x + Rx * FMath::Cos(Angle), Center.y + Ry * FMath::Sin(Angle)));
        }
        Draw.Line(MoveTemp(Curve), PaleBrass, 6, 1.5f);
    }
}

void SStaffMapCanvas::PaintUnits(const FMapDraw& Draw, const FProjection& Projection) const
{
    const auto Regiment = [&](const battle::Pose& Pose, const battle::FormationFootprint& Size,
        const FLinearColor& Color, int32 Order, bool bEmphasis)
    {
        const auto Center = Projection.At(Pose.position.x, Pose.position.y);
        const FVector2D Direction(FMath::Cos(Pose.yaw), Projection.YSign * FMath::Sin(Pose.yaw));
        const FVector2D Front = Direction * FMath::Max(7.0, Size.depth_m * .5 * Projection.PixelsPerMeter);
        const FVector2D Side = FVector2D(-Direction.Y, Direction.X) *
            FMath::Max(9.0, Size.width_m * .5 * Projection.PixelsPerMeter);
        const auto A = Center + Front + Side, B = Center + Front - Side;
        const auto C = Center - Front - Side, D = Center - Front + Side;
        Draw.Line({A, B, C, D, A}, Color, Order, bEmphasis ? 2.f : 1.35f);
        if (Order > 7)
        {
            const auto FrontCenter = Center + Front;
            const auto Arrow = FrontCenter + Direction * 7;
            Draw.Line({A, B}, Color, Order, 2.5f);
            Draw.Line({FrontCenter + Side.GetSafeNormal() * 3, Arrow, FrontCenter - Side.GetSafeNormal() * 3},
                Color, Order, 1.5f);
        }
    };

    const auto DraggedPoint = IsDragging() && Drag->Slot != INDEX_NONE && Pointer
        ? Edits->RegimentStart(*Pointer + Drag->Offset) : TOptional<FVector2D>();
    for (const auto& Unit : Units())
    {
        const auto& Pose = Unit.Actual;
        const auto Center = Projection.At(Pose.position.x, Pose.position.y);
        if (Unit.Individual != INDEX_NONE)
        {
            Draw.Line({Center + FVector2D(0, -4), Center + FVector2D(4, 0), Center + FVector2D(0, 4),
                Center + FVector2D(-4, 0), Center + FVector2D(0, -4)}, Unit.Team == 0 ? Azure : Scarlet, 8);
            continue;
        }

        const bool bSelected = Edits->IsCurrent() && Selected == Unit.Slot;
        const auto TeamColor = Unit.Team == 0 ? Azure : Scarlet;
        const auto Color = bSelected ? PaleBrass : TeamColor;
        if (Unit.Requested.position != Pose.position || Unit.Requested.yaw != Pose.yaw)
        {
            Regiment(Unit.Requested, Unit.Size, MutedInk.CopyWithNewOpacity(.72f), 7, false);
            Draw.Line({Projection.At(Unit.Requested.position.x, Unit.Requested.position.y), Center}, MutedInk, 7);
        }
        Regiment(Pose, Unit.Size, DraggedPoint && bSelected ? Color.CopyWithNewOpacity(.52f) : Color, 8, bSelected);
        const FString Number = FString::FromInt(MissionTeamSlot(Unit.Slot) + 1);
        Draw.Text(Center - FVector2D(3.0 * Number.Len(), 7), Number, 10, Ink, 9);
        if (DraggedPoint && bSelected)
        {
            auto Ghost = Pose;
            Ghost.position.x = float(DraggedPoint->X);
            Ghost.position.y = float(DraggedPoint->Y);
            Draw.Line({Center, Projection.At(*DraggedPoint)}, PaleBrass.CopyWithNewOpacity(.65f), 9);
            Regiment(Ghost, Unit.Size, PaleBrass, 10, true);
        }
    }
}

int32 SStaffMapCanvas::OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
    FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle&, bool) const
{
    const FMapDraw Draw{Geometry, Elements, Layer};
    Draw.Box(FVector2D::ZeroVector, Geometry.GetLocalSize(), Well, 0);
    const auto Projection = FProjection::Make(Geometry, *Draft, GetPlan());
    if (Projection.PixelsPerMeter <= 0)
        return Layer;

    PaintSurface(Draw, Projection);
    PaintUnits(Draw, Projection);
    if (IsDragging() && Drag->Slot == INDEX_NONE && Pointer)
    {
        const auto A = Projection.At(Drag->Anchor);
        const auto B = Projection.At(ClampPosition(*Pointer, Projection.Half));
        const FVector2D Min(FMath::Min(A.X, B.X), FMath::Min(A.Y, B.Y));
        const FVector2D Max(FMath::Max(A.X, B.X), FMath::Max(A.Y, B.Y));
        const auto Feature = BrushFeature(Tool);
        const bool bValid = Edits->BrushArea(Feature, Drag->Anchor, *Pointer).IsSet();
        Draw.Box(Min, Max - Min, MapTerrainColor(Feature).CopyWithNewOpacity(.63f), 5);
        Draw.Frame(Min, Max, bValid ? PaleBrass : Scarlet, 12, 1.5f);
    }
    const FVector2D North(Geometry.GetLocalSize().X - 22, 38);
    Draw.Text(North - FVector2D(5, 21), LOCTEXT("NorthCompass", "С").ToString(), 10, PaleBrass, 5);
    Draw.Line({North + FVector2D(-4, 2), North + FVector2D(0, -5), North + FVector2D(4, 2)}, Brass, 5);
    Draw.Line({North + FVector2D(0, -5), North + FVector2D(0, 9)}, Brass, 5);
    return Layer + 12;
}

TSharedRef<STextBlock> Label(const FText& Text, int32 Size, FLinearColor Color, bool bBold = false)
{
    return SNew(STextBlock).Text(Text).Font(FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size))
        .ColorAndOpacity(Color);
}

class SStaffMapEditor : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SStaffMapEditor) {}
        SLATE_ARGUMENT(FMissionPreset*, Draft)
        SLATE_ARGUMENT(const TOptional<FMissionAuthoringPreview>*, Preview)
        SLATE_ARGUMENT(const uint64*, Revision)
        SLATE_EVENT(FSimpleDelegate, OnChanged)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        Draft = Args._Draft;
        Canvas = SNew(SStaffMapCanvas).Draft(Draft).Preview(Args._Preview).Revision(Args._Revision).OnChanged(Args._OnChanged);
        const FMargin Gap(0, 0, 6, 0);
        ChildSlot
        [
            SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
            [
                SNew(SBox).WidthOverride(1100).HeightOverride(458)
                [
                    SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
                    .BorderBackgroundColor(Panel).Padding(12)
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                        [
                            SNew(SHorizontalBox)
                            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                            [Label(LOCTEXT("MapTitle", "Штабная карта"), 23, PaleBrass, true)]
                            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                            [
                                SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                                .ColorAndOpacity(MutedInk)
                                .Text_Lambda([this]
                                {
                                    return FText::Format(LOCTEXT("FieldDimensions", "Поле  {0} × {1} м"),
                                        FText::AsNumber(Draft->Field.width_m), FText::AsNumber(Draft->Field.height_m));
                                })
                            ]
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                        [
                            SNew(SHorizontalBox)
                            + SHorizontalBox::Slot().AutoWidth().Padding(Gap)
                            [ToolButton(ETool::Move, LOCTEXT("MoveTool", "Полки"), LOCTEXT("MoveTip", "Переместить полк на карте"), 95)]
                            + SHorizontalBox::Slot().AutoWidth().Padding(Gap)
                            [ToolButton(ETool::Forest, LOCTEXT("ForestTool", "Лес"), LOCTEXT("ForestTip", "Нанести лес"), 75)]
                            + SHorizontalBox::Slot().AutoWidth().Padding(Gap)
                            [ToolButton(ETool::Field, LOCTEXT("FieldTool", "Пашня"), LOCTEXT("FieldTip", "Нанести пашню"), 116)]
                            + SHorizontalBox::Slot().AutoWidth().Padding(Gap)
                            [ToolButton(ETool::Marsh, LOCTEXT("MarshTool", "Болото"), LOCTEXT("MarshTip", "Нанести болото"), 116)]
                            + SHorizontalBox::Slot().AutoWidth().Padding(Gap)
                            [ToolButton(ETool::Road, LOCTEXT("RoadTool", "Дорога"), LOCTEXT("RoadTip", "Нанести дорогу"), 116)]
                            + SHorizontalBox::Slot().AutoWidth().Padding(Gap)
                            [ToolButton(ETool::Erase, LOCTEXT("EraseTool", "Ластик"), LOCTEXT("EraseTip", "Стереть нанесённый участок"), 116)]
                            + SHorizontalBox::Slot().FillWidth(1)[SNew(SSpacer)]
                            + SHorizontalBox::Slot().AutoWidth()
                            [
                                SNew(SButton)
                                .HAlign(HAlign_Center)
                                .ContentPadding(FMargin(13, 4))
                                .IsFocusable(false)
                                .ToolTipText(LOCTEXT("UndoTip", "Отменить последнюю правку карты · Ctrl+Z над картой"))
                                .IsEnabled_Lambda([this] { return Canvas->CanUndo(); })
                                .OnClicked_Lambda([this] { return Canvas->Undo(); })
                                [Label(LOCTEXT("Undo", "Отменить правку"), 13, PaleBrass, true)]
                            ]
                        ]
                        + SVerticalBox::Slot().FillHeight(1)
                        [
                            SNew(SHorizontalBox)
                            + SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 9, 0)[Canvas.ToSharedRef()]
                            + SHorizontalBox::Slot().AutoWidth()[Inspector()]
                        ]
                    ]
                ]
            ]
        ];
    }

private:
    TSharedRef<SWidget> ToolButton(ETool Tool, const FText& Name, const FText& Hint, float Width)
    {
        return SNew(SBox).WidthOverride(Width).HeightOverride(32)
        [
            SNew(SButton)
            .HAlign(HAlign_Center)
            .VAlign(VAlign_Center)
            .ContentPadding(FMargin(6, 1))
            .IsFocusable(false)
            .IsEnabled_Lambda([this] { return !Draft->IsReadOnly(); })
            .ToolTipText(Hint)
            .ButtonColorAndOpacity_Lambda([this, Tool] { return Canvas->GetTool() == Tool ? Brass : FLinearColor(.26f, .34f, .43f); })
            .OnClicked_Lambda([this, Tool]
            {
                Canvas->PickTool(Tool);
                return FReply::Handled().SetUserFocus(Canvas.ToSharedRef(), EFocusCause::Mouse);
            })
            [Label(Name, 13, Ink, true)]
        ];
    }

    TSharedRef<SWidget> Inspector()
    {
        return SNew(SBox).WidthOverride(226)
        [
            SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
            .BorderBackgroundColor(Well).Padding(14)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
                [
                    SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold", 14)).ColorAndOpacity(PaleBrass)
                    .Text_Lambda([this] { return Canvas->Coordinates(); })
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
                [
                    SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13)).ColorAndOpacity(Ink)
                    .AutoWrapText(true).Text_Lambda([this] { return Canvas->ToolHint(); })
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 16, 0)
                    [Label(LOCTEXT("LegendBlue", "Синие"), 13, Azure, true)]
                    + SHorizontalBox::Slot().AutoWidth()
                    [Label(LOCTEXT("LegendOrange", "Оранжевые"), 13, Scarlet, true)]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
                [
                    SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12)).ColorAndOpacity(MutedInk)
                    .AutoWrapText(true)
                    .Text_Lambda([this]
                    {
                        if (Draft->IsReadOnly())
                            return LOCTEXT("ViewOnly", "Только просмотр");
                        return FText::Format(LOCTEXT("AreaCount", "Нанесено участков · {0} из {1}"),
                            Draft->PaintedTerrain.Num(), MissionMaxPaintedAreas);
                    })
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 15, 0, 0)
                [
                    SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold", 13)).ColorAndOpacity(PaleBrass)
                    .Text_Lambda([this] { return Canvas->SelectionLabel(); })
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 8)
                [
                    SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12)).ColorAndOpacity(MutedInk)
                    .AutoWrapText(true).Text_Lambda([this] { return Canvas->Feedback(); })
                ]
                + SVerticalBox::Slot().FillHeight(1)[SNew(SSpacer)]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12)).ColorAndOpacity(MutedInk)
                    .AutoWrapText(true)
                    .Text_Lambda([this]
                    {
                        return Draft->IsReadOnly() ? FText::GetEmpty() :
                            LOCTEXT("DragHelp", "Esc или правая кнопка — отмена перетаскивания");
                    })
                ]
            ]
        ];
    }

    FMissionPreset* Draft = nullptr;
    TSharedPtr<SStaffMapCanvas> Canvas;
};
}

TSharedRef<SWidget> MakeStaffMapEditor(FMissionPreset& Draft, const TOptional<FMissionAuthoringPreview>* Preview,
    FSimpleDelegate OnChanged, const uint64* Revision)
{
    return SNew(RegimentStaffMap::SStaffMapEditor).Draft(&Draft).Preview(Preview).Revision(Revision)
        .OnChanged(MoveTemp(OnChanged));
}

#undef LOCTEXT_NAMESPACE
