#include "RegimentMireStone.h"

#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RegimentFieldScenery.h"
#include "UObject/Package.h"
#include <array>

namespace
{
struct FMireStoneVariant
{
    FName StockPackage;
    const TCHAR* Replacement;
    float Tone;
    bool bFascia = false;
};

const FMireStoneVariant Variants[] = {
    {TEXT("/BattleScenery/Meshes/AntiqueFortress/Materials/M_FortAshlar"),
        TEXT("/Game/Battle/Materials/Terrain/M_RegimentMireStone.M_RegimentMireStone"), .39f},
    {TEXT("/BattleScenery/Meshes/AntiqueFortress/Materials/M_FortLimestone"),
        TEXT("/Game/Battle/Materials/Terrain/MI_RegimentMireLimestone.MI_RegimentMireLimestone"), .5f},
    {TEXT("/BattleScenery/Meshes/AntiqueFortress/Materials/M_FortPaving"),
        TEXT("/Game/Battle/Materials/Terrain/MI_RegimentMirePaving.MI_RegimentMirePaving"), .30f},
    {TEXT("/BattleScenery/Meshes/AntiqueFortress/Materials/M_FortOchre"),
        TEXT("/Game/Battle/Materials/Terrain/M_RegimentMireStone.M_RegimentMireStone"), .30f},
    {TEXT("/BattleScenery/Meshes/AntiqueFortress/Materials/M_FortCedar"),
        TEXT("/Game/Battle/Materials/Terrain/M_RegimentMireStone.M_RegimentMireStone"), .125f, true},
};

enum class EStonework { Dressing, Reveal, Shadow };
using FStoneRing = std::array<FVector, 4>;

struct FFortFace
{
    const FTransform& Instance;
    FVector Outward;
    double Surface;
    double Radius = 0.;

    FStoneRing Rectangle(double Along, double Height, double HalfWidth, double HalfHeight, double Depth) const
    {
        const auto Point = [&](double X, double Z)
        {
            const FVector Normal = Radius > 0. ?
                Outward.RotateAngleAxis(FMath::RadiansToDegrees(-X / Radius), FVector::UpVector) : Outward;
            const FVector Shift = Radius > 0. ? FVector::ZeroVector :
                X * FVector::CrossProduct(Outward, FVector::UpVector);
            return Instance.TransformPosition((Surface + Depth) * Normal + Shift + FVector(0., 0., Z));
        };
        return {Point(Along - HalfWidth, Height - HalfHeight), Point(Along + HalfWidth, Height - HalfHeight),
            Point(Along + HalfWidth, Height + HalfHeight), Point(Along - HalfWidth, Height + HalfHeight)};
    }
};

class FStoneworkMesh
{
public:
    FStoneworkMesh()
    {
        Mesh.EnableAttributes();
        Mesh.Attributes()->EnableMaterialID();
    }

    void Face(const FStoneRing& Corners, EStonework Surface)
    {
        const FVector Normal = FVector::CrossProduct(Corners[2] - Corners[0], Corners[1] - Corners[0]).GetSafeNormal();
        const FVector Edge = (Corners[1] - Corners[0]).GetSafeNormal();
        const FVector Up = FVector::CrossProduct(Edge, Normal);
        auto* Normals = Mesh.Attributes()->PrimaryNormals();
        auto* UVs = Mesh.Attributes()->PrimaryUV();
        int32 Vertices[4], NormalIds[4], UVIds[4];
        for (int32 I = 0; I < 4; ++I)
        {
            const auto& P = Corners[I];
            Vertices[I] = Mesh.AppendVertex(P);
            NormalIds[I] = Normals->AppendElement(FVector3f(Normal));
            UVIds[I] = UVs->AppendElement(FVector2f(FVector::DotProduct(Edge, P) / 320.,
                -FVector::DotProduct(Up, P) / 320.));
        }
        for (int32 I = 1; I < 3; ++I)
        {
            const int32 T = Mesh.AppendTriangle(Vertices[0], Vertices[I], Vertices[I + 1]);
            Normals->SetTriangle(T, {NormalIds[0], NormalIds[I], NormalIds[I + 1]});
            UVs->SetTriangle(T, {UVIds[0], UVIds[I], UVIds[I + 1]});
            Mesh.Attributes()->GetMaterialID()->SetValue(T, int32(Surface));
        }
    }

    void Band(const FStoneRing& Outer, const FStoneRing& Inner, EStonework Surface)
    {
        for (int32 I = 0; I < 4; ++I)
        {
            const int32 Next = (I + 1) % 4;
            Face({Outer[I], Outer[Next], Inner[Next], Inner[I]}, Surface);
        }
    }

    void ArrowSlit(const FFortFace& Facade, double Along, double Height)
    {
        // The stock wall stays solid. Its dressed face tapers back to that wall around a deep, splayed recess.
        // Measure the relief in height-scaled centimetres on the shallow platform parapet instances too.
        const auto Scale = Facade.Instance.GetScale3D();
        const double Depth = Facade.Radius > 0. ? 1. :
            Scale.Z / (FMath::Abs(Facade.Outward.X) > .5 ? Scale.X : Scale.Y);
        const auto Foot = Facade.Rectangle(Along, Height, 41., 73., -.8 * Depth);
        const auto Rim = Facade.Rectangle(Along, Height, 30., 62., 25. * Depth);
        const auto Mouth = Facade.Rectangle(Along, Height, 12., 51., 30. * Depth);
        const auto Back = Facade.Rectangle(Along, Height, 8., 38., 2. * Depth);
        Band(Foot, Rim, EStonework::Reveal);
        Band(Rim, Mouth, EStonework::Dressing);
        Band(Mouth, Back, EStonework::Reveal);
        Face(Back, EStonework::Shadow);
    }

    void Merlons(const FFortFace& Facade, double Deck, double Span)
    {
        // Follow the stock half-merlons at each end of a full parapet module.
        const double Pitch = (Span - 29.) / 6.;
        for (int32 I = -3; I <= 3; ++I)
        {
            const double Width = FMath::Abs(I) == 3 ? 29. : Pitch * .55;
            Face(Facade.Rectangle(Pitch * I, Deck + 75.5, .5 * Width - 1.6, 21.3, .7), EStonework::Dressing);
        }
    }

    UE::Geometry::FDynamicMesh3 Mesh;
};
}

UE::Geometry::FDynamicMesh3 RegimentMireStone::BuildStonework(const FRegimentFieldScenery& Layout)
{
    FStoneworkMesh Stone;
    const auto Wall = [&](const FTransform& At, double Deck)
    {
        const FVector Front(0., 1., 0.);
        const auto Scale = At.GetScale3D();
        Stone.Merlons({At, Front, 80.}, Deck, 500.);
        Stone.Merlons({At, -Front, -51.}, Deck, 500.);
        if (Scale.X < .36 * Scale.Z)
            return;
        if (Scale.Y < .5 * Scale.Z)
        {
            // The platform walls are under the parapet instances, 26 cm out from their axes.
            Stone.ArrowSlit({At, Front, 26. * Scale.Z / Scale.Y}, 0., Deck - 160.);
            return;
        }
        for (const auto& Out : {Front, -Front})
            Stone.ArrowSlit({At, Out, 76.5}, 0., Deck - 168.);
    };
    const auto SquareCrown = [&](const FTransform& At, double Deck)
    {
        for (const FVector& Out : {FVector(1., 0., 0.), FVector(0., 1., 0.),
             FVector(-1., 0., 0.), FVector(0., -1., 0.)})
        {
            Stone.Merlons({At, Out, 293.}, Deck, 586.);
            Stone.Merlons({At, -Out, -264.}, Deck, 586.);
        }
    };
    const auto SquareTower = [&](const FTransform& At)
    {
        SquareCrown(At, 998.);
        for (const FVector& Out : {FVector(1., 0., 0.), FVector(0., 1., 0.),
             FVector(-1., 0., 0.), FVector(0., -1., 0.)})
        {
            // Keep the upper slits below the deck-level archways of all four tower variants.
            const FFortFace Shaft{At, Out, 246.};
            Stone.ArrowSlit(Shaft, 0., 338.);
            Stone.ArrowSlit(Shaft, -65., 614.);
            Stone.ArrowSlit(Shaft, 65., 614.);
        }
    };
    const auto RoundTower = [&](const FTransform& At, bool bHigh)
    {
        // The roofed tower shaft has a 240 cm radius beneath its open wooden gallery.
        // Face the diagonal bays to leave the stock axial arches free.
        for (double Angle : {45., 135., 225., 315.})
        {
            const auto Out = FVector::ForwardVector.RotateAngleAxis(Angle, FVector::UpVector);
            Stone.ArrowSlit({At, Out, 240., 240.}, 0., bHigh ? 544. : 312.);
        }
    };
    for (const auto& Entry : Layout.Instances)
    {
        const FString Name = Entry.Key.ToString();
        if (Name == TEXT("AntiqueFortress/FortWall") || Name == TEXT("AntiqueFortress/FortWallHigh"))
        {
            const double Deck = Name == TEXT("AntiqueFortress/FortWall") ? 480. : 720.;
            for (const auto& At : Entry.Value)
                Wall(At, Deck);
        }
        else if (Name.StartsWith(TEXT("AntiqueFortress/FortTowerHigh")))
        {
            for (const auto& At : Entry.Value)
                SquareTower(At);
        }
        else if (Name == TEXT("RoyalCastle/TowerRound") || Name == TEXT("RoyalCastle/TowerRoundHigh"))
        {
            for (const auto& At : Entry.Value)
                RoundTower(At, Name == TEXT("RoyalCastle/TowerRoundHigh"));
        }
    }
    for (const auto& Gatehouse : {Layout.OpenFortressGatehouse, Layout.OpenLowerGatehouse})
        if (Gatehouse)
            SquareCrown(*Gatehouse, 775.);
    return MoveTemp(Stone.Mesh);
}

void RegimentMireStone::Apply(UPrimitiveComponent& Component, const FVector& BoardOrigin)
{
    const auto* Static = Cast<UStaticMeshComponent>(&Component);
    const auto* Mesh = Static ? Static->GetStaticMesh().Get() : nullptr;
    const bool bRoundTower = Mesh &&
        (Mesh->GetFName() == TEXT("TowerRound") || Mesh->GetFName() == TEXT("TowerRoundHigh"));
    UMaterialInstanceDynamic* Overrides[UE_ARRAY_COUNT(Variants)] = {};
    for (int32 Slot = 0; Slot < Component.GetNumMaterials(); ++Slot)
    {
        const auto* Stock = Component.GetMaterial(Slot);
        if (!Stock)
            continue;

        const FName Package = Stock->GetOutermost()->GetFName();
        for (int32 Variant = 0; Variant < UE_ARRAY_COUNT(Variants); ++Variant)
        {
            const auto& Surface = Variants[Variant];
            if (Surface.StockPackage != Package || (Surface.bFascia && !bRoundTower))
                continue;

            auto*& Override = Overrides[Variant];
            if (!Override)
            {
                if (auto* Parent = LoadObject<UMaterialInterface>(nullptr, Surface.Replacement))
                {
                    Override = UMaterialInstanceDynamic::Create(Parent, &Component);
                    Override->SetVectorParameterValue(TEXT("BoardOrigin"),
                        FLinearColor(BoardOrigin.X, BoardOrigin.Y, BoardOrigin.Z));
                    Override->SetScalarParameterValue(TEXT("StoneTone"), Surface.Tone);
                    Override->SetScalarParameterValue(TEXT("StoneSpecular"), .11f);
                    if (Surface.bFascia)
                    {
                        // This round-tower slot is only the cedar drip edge beneath the slate.
                        // Weather all three cedar maps through the grayscale shader.
                        Override->SetTextureParameterValue(TEXT("StoneAlbedo"), LoadObject<UTexture>(nullptr,
                            TEXT("/BattleScenery/Meshes/AntiqueFortress/Textures/T_Cedar_Color.T_Cedar_Color")));
                        Override->SetTextureParameterValue(TEXT("StoneNormal"), LoadObject<UTexture>(nullptr,
                            TEXT("/BattleScenery/Meshes/AntiqueFortress/Textures/T_Cedar_Normal.T_Cedar_Normal")));
                        Override->SetTextureParameterValue(TEXT("StoneORM"), LoadObject<UTexture>(nullptr,
                            TEXT("/BattleScenery/Meshes/AntiqueFortress/Textures/T_Cedar_ORM.T_Cedar_ORM")));
                    }
                }
            }

            if (Override)
                Component.SetMaterial(Slot, Override);
            break;
        }
    }
}
