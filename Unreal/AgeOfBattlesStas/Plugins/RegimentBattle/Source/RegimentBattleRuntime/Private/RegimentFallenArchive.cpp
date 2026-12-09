#include "RegimentFallenArchive.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Misc/ConfigCacheIni.h"
#include "RegimentAncientFigures.h"
#include "RegimentFallenPresentation.h"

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
    const FVector& Normal, uint64 UnitId)
{
    Placements[int32(bMounted)][Side].Add({FVector3f(Location), FVector3f(Normal), float(Yaw), UnitId});
    bNeedsPresent = true;
}

void FRegimentFallenArchive::Remove(uint64 UnitId)
{
    if (UnitId == 0)
        return;

    for (int32 Type = 0; Type < Types; ++Type)
        for (int32 Side = 0; Side < Sides; ++Side)
        {
            auto& Poses = Placements[Type][Side];
            auto* Component = Components[Type][Side].Get();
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
    for (int32 Type = 0; Type < Types; ++Type)
        for (int32 Side = 0; Side < Sides; ++Side)
        {
            auto& Poses = Placements[Type][Side];
            const int32 Index = Poses.IndexOfByPredicate([UnitId](const FPlacement& Pose) { return Pose.UnitId == UnitId; });
            if (Index == INDEX_NONE)
                continue;
            auto& Pose = Poses[Index];
            Pose.Location = FVector3f(Location);
            Pose.Normal = FVector3f(Normal);
            if (auto* Component = Components[Type][Side].Get(); Component && Index < Component->GetInstanceCount())
                Component->UpdateInstanceTransform(Index, RegimentGroundedFallenPose(Component->GetStaticMesh()->GetBoundingBox(),
                    Location, FQuat(FVector::UpVector, Pose.Yaw), FVector::OneVector, Normal), true, true, true);
            return;
        }
}

void FRegimentFallenArchive::Present(AActor& Owner, UMaterialInterface* Base,
    UMaterialInterface* Blue, UMaterialInterface* Orange)
{
    if (!bEnabled || !bNeedsPresent)
        return;
    bNeedsPresent = false;
    for (int32 Type = 0; Type < Types; ++Type)
        for (int32 Side = 0; Side < Sides; ++Side)
        {
            const auto& Poses = Placements[Type][Side];
            if (Poses.IsEmpty())
                continue;
            auto* Component = Components[Type][Side].Get();
            if (!Component)
            {
                auto& Mesh = Meshes[Type];
                if (!Mesh)
                    Mesh.Reset(MakeRegimentAncientMesh(Owner, BuildRegimentArchivedFallen(Type != 0), Base, PaintSlots[Type]));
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
                if (auto* Paint = Side == 0 ? Blue : Orange; Paint && PaintSlots[Type] != INDEX_NONE)
                    Component->SetMaterial(PaintSlots[Type], Paint);
                Component->RegisterComponent();
                Components[Type][Side] = Component;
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
            }
        }
}

int32 FRegimentFallenArchive::Count() const
{
    int32 Result = 0;
    for (const auto& Teams : Placements)
        for (const auto& Poses : Teams)
            Result += Poses.Num();
    return Result;
}

int32 FRegimentFallenArchive::RenderedCount() const
{
    int32 Result = 0;
    for (const auto& Teams : Components)
        for (const auto& Entry : Teams)
            if (const auto* Component = Entry.Get())
                Result += Component->GetInstanceCount();
    return Result;
}

void FRegimentFallenArchive::RemoveComponents()
{
    for (auto& Teams : Components)
        for (auto& Entry : Teams)
        {
            if (auto* Component = Entry.Get())
                Component->DestroyComponent();
            Entry.Reset();
        }
}

void FRegimentFallenArchive::Destroy()
{
    RemoveComponents();
    for (auto& Mesh : Meshes)
        Mesh.Reset();
    for (auto& Teams : Placements)
        for (auto& Poses : Teams)
            Poses.Empty();
    bEnabled = false;
    bNeedsPresent = false;
}
