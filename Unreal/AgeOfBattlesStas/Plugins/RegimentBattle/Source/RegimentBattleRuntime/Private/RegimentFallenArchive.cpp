#include "RegimentFallenArchive.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Misc/ConfigCacheIni.h"
#include "RegimentAncientFigures.h"
#include "RegimentFallenPresentation.h"
#include "RegimentFigureAppearance.h"

namespace RegimentFallenSettings
{
namespace
{
constexpr const TCHAR* Section = TEXT("RegimentPresentation");
constexpr const TCHAR* Key = TEXT("KeepFallen");

bool& Choice()
{
    static bool bKeep = []
    {
        bool bValue = false;
        if (GConfig && !GGameUserSettingsIni.IsEmpty())
            GConfig->GetBool(Section, Key, bValue, GGameUserSettingsIni);
        return bValue;
    }();
    return bKeep;
}
}

bool KeepFallen()
{
    return Choice();
}

void SetKeepFallen(bool bKeep)
{
    Choice() = bKeep;
    if (GConfig && !GGameUserSettingsIni.IsEmpty())
    {
        GConfig->SetBool(Section, Key, bKeep, GGameUserSettingsIni);
        GConfig->Flush(false, GGameUserSettingsIni);
    }
}
}

bool FRegimentFallenArchive::SetEnabled(bool bKeep)
{
    if (bEnabled == bKeep)
        return false;
    bEnabled = bKeep;
    bNeedsPresent = bKeep;
    if (!bEnabled)
        RemoveComponents();
    return true;
}

void FRegimentFallenArchive::Add(const FVector& Location, double Yaw, int32 Side, bool bMounted,
    const FVector& Normal, uint64 UnitId, ERegimentHistoricalFigure Style)
{
    const bool bKeepStyle = RegimentUsesStyledFallen(Style) || (bMounted && !RegimentUsesHorseCoat(Style));
    const int32 Type = bKeepStyle ? 2 + int32(Style) * 2 + int32(bMounted) : int32(bMounted);
    Buckets.FindOrAdd(Type).Placements[Side].Add({FVector3f(Location), FVector3f(Normal), float(Yaw), UnitId});
    bNeedsPresent = true;
}

void FRegimentFallenArchive::Remove(uint64 UnitId)
{
    if (UnitId == 0)
        return;

    for (auto& Bucket : Buckets)
        for (int32 Side = 0; Side < Sides; ++Side)
        {
            auto& Poses = Bucket.Value.Placements[Side];
            auto* Component = Bucket.Value.Components[Side].Get();
            for (int32 Index = Poses.Num() - 1; Index >= 0; --Index)
            {
                if (Poses[Index].UnitId != UnitId)
                    continue;
                const int32 Uploaded = Component ? Component->GetInstanceCount() : 0;
                if (Index < Uploaded)
                {
                    if (!Component->RemoveInstance(Index))
                    {
                        Component->ClearInstances();
                        bNeedsPresent = true;
                    }
                    else if (Component->SupportsRemoveSwap())
                    {
                        // Mirror Unreal's swap inside the uploaded prefix before compacting pending poses.
                        Poses.Swap(Index, Uploaded - 1);
                        Poses.RemoveAtSwap(Uploaded - 1, 1, EAllowShrinking::No);
                        continue;
                    }
                    else
                    {
                        Poses.RemoveAt(Index, 1, EAllowShrinking::No);
                        continue;
                    }
                }
                Poses.RemoveAtSwap(Index, 1, EAllowShrinking::No);
            }
        }
}

void FRegimentFallenArchive::Relocate(uint64 UnitId, const FVector& Location, const FVector& Normal)
{
    for (auto& Bucket : Buckets)
        for (int32 Side = 0; Side < Sides; ++Side)
        {
            auto& Poses = Bucket.Value.Placements[Side];
            const int32 Index = Poses.IndexOfByPredicate([UnitId](const FPlacement& Pose) { return Pose.UnitId == UnitId; });
            if (Index == INDEX_NONE)
                continue;
            auto& Pose = Poses[Index];
            Pose.Location = FVector3f(Location);
            Pose.Normal = FVector3f(Normal);
            if (auto* Component = Bucket.Value.Components[Side].Get(); Component && Index < Component->GetInstanceCount())
                Component->UpdateInstanceTransform(Index, RegimentGroundedFallenPose(Component->GetStaticMesh()->GetBoundingBox(),
                    Location, FQuat(FVector::UpVector, Pose.Yaw), FVector::OneVector, Normal), true, true, true);
            return;
        }
}

void FRegimentFallenArchive::Present(AActor& Owner, UMaterialInterface* Base,
    UMaterialInterface* Blue, UMaterialInterface* Orange, UMaterialInterface* PartMaterial)
{
    if (!bEnabled || !bNeedsPresent)
        return;
    bNeedsPresent = false;
    for (auto& Bucket : Buckets)
        for (int32 Side = 0; Side < Sides; ++Side)
        {
            const auto& Poses = Bucket.Value.Placements[Side];
            if (Poses.IsEmpty())
                continue;
            auto* Component = Bucket.Value.Components[Side].Get();
            if (!Component)
            {
                auto& Mesh = Bucket.Value.Mesh;
                if (!Mesh)
                    Mesh.Reset(MakeRegimentAncientMesh(Owner, BuildRegimentArchivedFallen((Bucket.Key & 1) != 0,
                        Bucket.Key >= 2 ? ERegimentHistoricalFigure((Bucket.Key - 2) / 2) : ERegimentHistoricalFigure::None),
                        Base, Bucket.Value.PaintSlot, Bucket.Key == 1 ? &Bucket.Value.CoatSlot : nullptr,
                        ERegimentAncientMaterial::Bay));
                if (!Mesh)
                    continue;
                Component = NewObject<UInstancedStaticMeshComponent>(&Owner);
                Owner.AddInstanceComponent(Component);
                Component->SetupAttachment(Owner.GetRootComponent());
                Component->SetStaticMesh(Mesh.Get());
                Component->SetRemoveSwap();
                Component->SetCastShadow(false);
                Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                Component->SetCanEverAffectNavigation(false);
                Component->SetMobility(EComponentMobility::Movable);
                Component->PrimaryComponentTick.bCanEverTick = false;
                if (auto* Paint = Side == 0 ? Blue : Orange; Paint && Bucket.Value.PaintSlot != INDEX_NONE)
                    Component->SetMaterial(Bucket.Value.PaintSlot, Paint);
                if (Bucket.Value.CoatSlot != INDEX_NONE && PartMaterial)
                {
                    Component->SetMaterial(Bucket.Value.CoatSlot, PartMaterial);
                    Component->SetNumCustomDataFloats(RegimentFigurePartDataCount);
                }
                Component->RegisterComponent();
                Bucket.Value.Components[Side] = Component;
            }
            const int32 Uploaded = Component->GetInstanceCount();
            if (Uploaded < Poses.Num())
            {
                TArray<FTransform> Added;
                Added.Reserve(Poses.Num() - Uploaded);
                for (int32 Index = Uploaded; Index < Poses.Num(); ++Index)
                {
                    const auto& Pose = Poses[Index];
                    Added.Add(RegimentGroundedFallenPose(Component->GetStaticMesh()->GetBoundingBox(),
                        FVector(Pose.Location), FQuat(FVector::UpVector, Pose.Yaw), FVector::OneVector,
                        FVector(Pose.Normal).GetSafeNormal()));
                }
                Component->AddInstances(Added, false, true, false);
                if (Component->NumCustomDataFloats == RegimentFigurePartDataCount)
                {
                    TArray<float> Colors;
                    Colors.Reserve(Added.Num() * RegimentFigurePartDataCount);
                    for (int32 Index = Uploaded; Index < Poses.Num(); ++Index)
                    {
                        const auto Coat = RegimentFigureAppearance(Poses[Index].UnitId).Coat.Body;
                        Colors.Append({Coat.R, Coat.G, Coat.B, float(ERegimentFigureSurface::Leather)});
                    }
                    Component->SetCustomData(Uploaded, Poses.Num() - 1, MakeArrayView<const float>(Colors.GetData(), Colors.Num()));
                }
            }
        }
}

int32 FRegimentFallenArchive::Count() const
{
    int32 Result = 0;
    for (const auto& Bucket : Buckets)
        for (const auto& Poses : Bucket.Value.Placements)
            Result += Poses.Num();
    return Result;
}

int32 FRegimentFallenArchive::RenderedCount() const
{
    int32 Result = 0;
    for (const auto& Bucket : Buckets)
        for (const auto& Entry : Bucket.Value.Components)
            if (const auto* Component = Entry.Get())
                Result += Component->GetInstanceCount();
    return Result;
}

void FRegimentFallenArchive::RemoveComponents()
{
    for (auto& Bucket : Buckets)
        for (auto& Entry : Bucket.Value.Components)
        {
            if (auto* Component = Entry.Get())
                Component->DestroyComponent();
            Entry.Reset();
        }
}

void FRegimentFallenArchive::Destroy()
{
    RemoveComponents();
    Buckets.Reset();
    bEnabled = false;
    bNeedsPresent = false;
}
