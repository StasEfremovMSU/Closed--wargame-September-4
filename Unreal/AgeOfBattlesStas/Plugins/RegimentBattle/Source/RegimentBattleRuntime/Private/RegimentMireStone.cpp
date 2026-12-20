#include "RegimentMireStone.h"

#include "Components/PrimitiveComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/Package.h"

namespace
{
struct FMireStoneVariant
{
    FName StockPackage;
    const TCHAR* Replacement;
    float Tone;
};

const FMireStoneVariant Variants[] = {
    {TEXT("/BattleScenery/Meshes/AntiqueFortress/Materials/M_FortAshlar"),
        TEXT("/Game/Battle/Materials/Terrain/M_RegimentMireStone.M_RegimentMireStone"), .095f},
    {TEXT("/BattleScenery/Meshes/AntiqueFortress/Materials/M_FortLimestone"),
        TEXT("/Game/Battle/Materials/Terrain/MI_RegimentMireLimestone.MI_RegimentMireLimestone"), .17f},
    {TEXT("/BattleScenery/Meshes/AntiqueFortress/Materials/M_FortPaving"),
        TEXT("/Game/Battle/Materials/Terrain/MI_RegimentMirePaving.MI_RegimentMirePaving"), .21f},
};
}

void RegimentMireStone::Apply(UPrimitiveComponent& Component, const FVector& BoardOrigin)
{
    UMaterialInstanceDynamic* Overrides[UE_ARRAY_COUNT(Variants)] = {};
    for (int32 Slot = 0; Slot < Component.GetNumMaterials(); ++Slot)
    {
        const auto* Stock = Component.GetMaterial(Slot);
        if (!Stock)
            continue;

        const FName Package = Stock->GetOutermost()->GetFName();
        for (int32 Variant = 0; Variant < UE_ARRAY_COUNT(Variants); ++Variant)
        {
            if (Variants[Variant].StockPackage != Package)
                continue;

            auto*& Override = Overrides[Variant];
            if (!Override)
            {
                if (auto* Parent = LoadObject<UMaterialInterface>(nullptr, Variants[Variant].Replacement))
                {
                    Override = UMaterialInstanceDynamic::Create(Parent, &Component);
                    Override->SetVectorParameterValue(TEXT("BoardOrigin"),
                        FLinearColor(BoardOrigin.X, BoardOrigin.Y, BoardOrigin.Z));
                    Override->SetScalarParameterValue(TEXT("StoneTone"), Variants[Variant].Tone);
                    Override->SetScalarParameterValue(TEXT("StoneSpecular"), .11f);
                }
            }

            if (Override)
                Component.SetMaterial(Slot, Override);
            break;
        }
    }
}
