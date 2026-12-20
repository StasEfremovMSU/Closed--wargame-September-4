#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/DynamicMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "RegimentMarchBoard.h"
#include "RegimentMissionAuthoring.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMireStoneCoverageTest, "RegimentBattle.Mergon.MireStoneCoverage",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMireStoneCoverageTest::RunTest(const FString&)
{
    const FGuid GoldenLion(0x18627BCD, 0x68974E3C, 0xA25685F0, 0x263244F1);
    FMissionPreset Preset;
    if (!TestTrue(TEXT("The real Golden Lion scenario loads"), RegimentMissionPresets::LoadBuiltIn(GoldenLion, Preset)))
        return false;

    const FVector Origin(2100., -4300., 724.);
    const FLinearColor ExpectedOrigin(2100.f, -4300.f, 724.f);
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Owner = World->SpawnActor<AActor>();
    {
        FRegimentMarchBoard Board(*Owner, Origin, false);
        Board.SetTerrain(Preset, ERegimentBoardTerrainContext::Battle);

        const auto StoneKind = [](const UMaterialInterface* Material) -> const TCHAR*
        {
            if (Material)
            {
                const FName Name = Material->GetFName();
                if (Name == TEXT("M_FortAshlar"))
                    return TEXT("Ashlar");
                if (Name == TEXT("M_FortLimestone"))
                    return TEXT("Limestone");
                if (Name == TEXT("M_FortPaving"))
                    return TEXT("Paving");
            }
            return nullptr;
        };
        const auto UsesMireStone = [](const UMaterialInterface* Surface)
        {
            return Surface && Surface->GetMaterial()->GetFName() == TEXT("M_RegimentMireStone");
        };
        const auto CheckSurface = [&](const UMaterialInterface* Surface, const TCHAR* Kind, const FString& Label)
        {
            if (!TestTrue(Label + TEXT(" has the Golden Lion masonry material"), UsesMireStone(Surface)))
                return;

            FLinearColor ActualOrigin;
            TestTrue(Label + TEXT(" samples moisture relative to the board"),
                Surface->GetVectorParameterValue(FMaterialParameterInfo(TEXT("BoardOrigin")), ActualOrigin) &&
                ActualOrigin.Equals(ExpectedOrigin));

            UTexture* Albedo = nullptr;
            TestTrue(Label + TEXT(" keeps the authored surface texture"),
                Surface->GetTextureParameterValue(FMaterialParameterInfo(TEXT("StoneAlbedo")), Albedo) &&
                Albedo && Albedo->GetName() == FString::Printf(TEXT("T_%s_Color"), Kind));
        };

        TSet<FName> StoneMeshes;
        TSet<FName> PreservedMaterials;
        const auto CheckSlot = [&](const UPrimitiveComponent& Component, const UMaterialInterface* Stock,
                                   FName Mesh, int32 Slot)
        {
            const auto* Surface = Component.GetMaterial(Slot);
            const FString Label = FString::Printf(TEXT("%s slot %d"), *Mesh.ToString(), Slot);
            if (const auto* Kind = StoneKind(Stock))
            {
                StoneMeshes.Add(Mesh);
                CheckSurface(Surface, Kind, Label);
                return true;
            }
            if (Stock)
                PreservedMaterials.Add(Stock->GetFName());
            TestTrue(Label + TEXT(" retains its original material"), Surface == Stock);
            return false;
        };

        for (auto* Component : TInlineComponentArray<UInstancedStaticMeshComponent*>(Owner))
        {
            if (const auto* Mesh = Component->GetStaticMesh().Get())
                for (int32 Slot = 0; Slot < Mesh->GetStaticMaterials().Num(); ++Slot)
                    CheckSlot(*Component, Mesh->GetMaterial(Slot), Mesh->GetFName(), Slot);
        }
        for (FName Mesh : {FName(TEXT("FortWall")), FName(TEXT("FortWalkBridge")),
                 FName(TEXT("TowerRound")), FName(TEXT("TowerRoundHigh"))})
            TestTrue(Mesh.ToString() + TEXT(" contributes masonry slots"), StoneMeshes.Contains(Mesh));

        int32 Gatehouses = 0;
        for (auto* Component : TInlineComponentArray<USkeletalMeshComponent*>(Owner))
        {
            const auto* Mesh = Component->GetSkeletalMeshAsset();
            if (!Mesh || Mesh->GetFName() != TEXT("FortGatehouse"))
                continue;
            bool bHasStone = false;
            const auto& Materials = Mesh->GetMaterials();
            for (int32 Slot = 0; Slot < Materials.Num(); ++Slot)
                bHasStone |= CheckSlot(*Component, Materials[Slot].MaterialInterface, Mesh->GetFName(), Slot);
            if (bHasStone)
                ++Gatehouses;
        }
        TestEqual(TEXT("Both animated gatehouses contribute masonry slots"), Gatehouses, 2);
        TestTrue(TEXT("The red trim is unchanged"), PreservedMaterials.Contains(TEXT("M_FortOchre")));
        TestTrue(TEXT("The wood is unchanged"), PreservedMaterials.Contains(TEXT("M_FortCedar")));

        TSet<FString> ProceduralStone;
        for (auto* Component : TInlineComponentArray<UDynamicMeshComponent*>(Owner))
        {
            const auto* Surface = Component->GetMaterial(0);
            UTexture* Albedo = nullptr;
            if (UsesMireStone(Surface) &&
                Surface->GetTextureParameterValue(FMaterialParameterInfo(TEXT("StoneAlbedo")), Albedo) && Albedo)
                ProceduralStone.Add(Albedo->GetName());
            else if (const auto* Kind = StoneKind(Surface))
                AddError(FString::Printf(TEXT("The procedural %s still uses its stock material"), Kind));
        }
        TestTrue(TEXT("Procedural foundations and court paving both use mire stone"),
            ProceduralStone.Contains(TEXT("T_Ashlar_Color")) && ProceduralStone.Contains(TEXT("T_Paving_Color")));
    }
    World->DestroyWorld(false);
    return true;
}

#endif
