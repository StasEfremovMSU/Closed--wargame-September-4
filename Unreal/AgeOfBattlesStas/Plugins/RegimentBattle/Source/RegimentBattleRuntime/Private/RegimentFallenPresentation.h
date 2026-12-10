#pragma once

#include "Containers/Deque.h"
#include "Math/Box.h"
#include "Math/Color.h"
#include "Math/Transform.h"

class UStaticMesh;
struct FRegimentAncientFigure;
enum class ERegimentHistoricalFigure : uint8;

inline constexpr uint64 RegimentFallenLifetimeTicks = 160;

enum class ERegimentFallenEquipment : uint8
{
    Blade, Dagger, Polearm, Bow, Crossbow, Musket, Staff, Javelin, Sling, Standard
};
inline constexpr double RegimentFallenPikeModelLength = 242.0;

FRegimentAncientFigure BuildRegimentFallenBody(ERegimentHistoricalFigure Style, bool bFallbackFaceCovered);
FRegimentAncientFigure BuildRegimentFallenBody(ERegimentHistoricalFigure Style);
FRegimentAncientFigure BuildRegimentFallenMount(ERegimentHistoricalFigure Style);
FRegimentAncientFigure BuildRegimentFallenEquipment(ERegimentFallenEquipment Equipment);

inline FTransform RegimentGroundedFallenPose(const FBox& Bounds, FVector Location, const FQuat& Rotation,
    FVector Scale, const FVector& Normal = FVector::UpVector)
{
    // Fit the bounds in the plane's own frame to avoid pinning an uphill
    // corner of a world-aligned box and leaving the rest above the ground.
    const FQuat Tilt = FQuat::FindBetweenNormals(FVector::UpVector, Normal);
    const double Bottom = Bounds.TransformBy(FTransform(Rotation, FVector::ZeroVector, Scale)).Min.Z;
    return FTransform(Tilt * Rotation, Location + Normal * (2. - Bottom), Scale);
}

struct FRegimentFallenPiece
{
    const UStaticMesh* Mesh;
    FTransform Pose;
    FLinearColor Tint;
};

struct FRegimentFallenProxy
{
    FVector Location;
    TArray<FRegimentFallenPiece, TInlineAllocator<6>> Pieces;
    uint64 ExpiresAt = 0;
    uint64 UnitId = 0;
};

class FRegimentFallenProxies
{
public:
    static constexpr int32 MaxBodies = 160;

    void Add(FRegimentFallenProxy Body, uint64 Tick)
    {
        if (Bodies.Num() == MaxBodies)
            Bodies.PopFirst();
        Body.ExpiresAt = Tick + RegimentFallenLifetimeTicks;
        Bodies.PushLast(MoveTemp(Body));
        bChanged = true;
    }

    void Remove(uint64 UnitId)
    {
        if (UnitId == 0)
            return;
        int32 Kept = 0;
        for (int32 Index = 0; Index < Bodies.Num(); ++Index)
        {
            if (Bodies[Index].UnitId == UnitId)
                continue;
            if (Kept != Index)
                Bodies[Kept] = MoveTemp(Bodies[Index]);
            ++Kept;
        }
        if (Kept < Bodies.Num())
        {
            while (Bodies.Num() > Kept)
                Bodies.PopLast();
            bChanged = true;
        }
    }

    void Relocate(uint64 UnitId, const FVector& Location)
    {
        for (int32 Index = 0; Index < Bodies.Num(); ++Index)
        {
            auto& Body = Bodies[Index];
            if (Body.UnitId != UnitId)
                continue;
            const auto Shift = Location - Body.Location;
            for (auto& Piece : Body.Pieces)
                Piece.Pose.AddToTranslation(Shift);
            Body.Location = Location;
            bChanged = true;
            return;
        }
    }

    bool TakeChanges(double Tick)
    {
        while (!Bodies.IsEmpty() && Tick >= double(Bodies.First().ExpiresAt))
        {
            Bodies.PopFirst();
            bChanged = true;
        }

        const bool bRebuild = bChanged;
        bChanged = false;
        return bRebuild;
    }

    const TDeque<FRegimentFallenProxy>& GetBodies() const { return Bodies; }

private:
    TDeque<FRegimentFallenProxy> Bodies;
    bool bChanged = false;
};
