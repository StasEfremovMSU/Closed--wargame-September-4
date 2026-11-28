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
    Blade, Dagger, Polearm, Bow, Crossbow, Musket, Staff, Javelin, Sling, Standard, Drum
};
inline constexpr double RegimentFallenPikeModelLength = 242.0;

FRegimentAncientFigure BuildRegimentFallenBody(ERegimentHistoricalFigure Style, bool bFallbackFaceCovered);
FRegimentAncientFigure BuildRegimentFallenBody(ERegimentHistoricalFigure Style);
FRegimentAncientFigure BuildRegimentFallenMount(ERegimentHistoricalFigure Style);
FRegimentAncientFigure BuildRegimentFallenEquipment(ERegimentFallenEquipment Equipment);

inline FTransform RegimentGroundedFallenPose(const FBox& Bounds, FVector Location, const FQuat& Rotation, FVector Scale)
{
    FTransform Pose(Rotation, Location, Scale);
    const double Bottom = Bounds.TransformBy(Pose).Min.Z;
    Pose.AddToTranslation(FVector(0, 0, Location.Z - Bottom + 2.0));
    return Pose;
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
