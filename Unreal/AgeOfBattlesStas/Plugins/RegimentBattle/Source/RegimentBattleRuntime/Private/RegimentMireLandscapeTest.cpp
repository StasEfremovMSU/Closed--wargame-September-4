#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/DynamicMeshComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "RegimentMarchBoard.h"
#include "RegimentMissionPreset.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentGoldenLionMireTest, "RegimentBattle.Mergon.GoldenLionMire",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentGoldenLionMireTest::RunTest(const FString&)
{
    constexpr auto LionId = FGuid(0x18627BCD, 0x68974E3C, 0xA25685F0, 0x263244F1);
    FMissionPreset Preset;
    if (!TestTrue(TEXT("Golden Lion is an authored mission"), RegimentMissionPresets::LoadBuiltIn(LionId, Preset)))
        return false;

    UPackage* Package = CreatePackage(TEXT("/Game/Battle/Maps/UEDPIE_157_RegimentField"));
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("GoldenLionMireWorld"), Package);
    World->StreamingLevelsPrefix = TEXT("UEDPIE_157_");
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    auto* Owner = World->SpawnActor<AActor>();
    {
        FRegimentMarchBoard Board(*Owner, FVector::ZeroVector, false);
        const auto Fog = [&]() -> const UExponentialHeightFogComponent*
        {
            for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
                return It->GetComponent();
            return nullptr;
        };
        const auto MireMeshes = [&]()
        {
            return TInlineComponentArray<UDynamicMeshComponent*>(Owner).FilterByPredicate([](const auto* Surface)
            {
                return Surface->ComponentHasTag(TEXT("MireSedge")) || Surface->ComponentHasTag(TEXT("MireDeadwood")) ||
                    Surface->ComponentHasTag(TEXT("MirePools"));
            });
        };
        const auto HasIronWater = [&]()
        {
            return TInlineComponentArray<UDynamicMeshComponent*>(Owner).ContainsByPredicate([](const auto* Surface)
            {
                const auto* Material = Surface->GetMaterial(0);
                FLinearColor Color;
                return !Surface->ComponentHasTag(TEXT("MirePools")) && Material &&
                    Material->GetVectorParameterValue(FMaterialParameterInfo(TEXT("FlowDirection")), Color) &&
                    Material->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Color")), Color) &&
                    Color.R > 2.f * Color.G && Color.G > Color.B;
            });
        };

        const auto HasSky = [&](FName Sky)
        {
            return TInlineComponentArray<UStaticMeshComponent*>(Owner).ContainsByPredicate([&](const auto* Component)
            {
                const auto* Material = Cast<UMaterialInstanceDynamic>(Component->GetMaterial(0));
                return Material && Material->Parent && Material->Parent->GetFName() == Sky;
            });
        };

        Board.SetTerrain(Preset.Terrain, Preset.Field);
        const auto* Baseline = Fog();
        const FLinearColor BaselineHaze = Baseline ? Baseline->FogInscatteringLuminance : FLinearColor::Black;

        Board.SetTerrain(Preset, ERegimentBoardTerrainContext::Battle);
        const auto Surfaces = MireMeshes();
        for (const FName Layer : {FName(TEXT("MireSedge")), FName(TEXT("MireDeadwood")), FName(TEXT("MirePools"))})
        {
            TestTrue(Layer.ToString() + TEXT(" has visible geometry and extends beyond the field"),
                Surfaces.ContainsByPredicate([&](auto* Surface)
                {
                    return Surface->ComponentHasTag(Layer) && Surface->GetDynamicMesh()->GetTriangleCount() > 0;
                }) && Surfaces.ContainsByPredicate([&](const auto* Surface)
                {
                    return Surface->ComponentHasTag(Layer) &&
                        Surface->Bounds.GetBox().GetExtent().X > 100. * Preset.Field.HalfWidth();
                }));
        }
        TestTrue(TEXT("The river has an iron-oxide color"), HasIronWater());
        TestTrue(TEXT("Golden Lion uses the storm sky"), HasSky(TEXT("M_RegimentMireSky")));
        if (const auto* Haze = Fog())
            TestTrue(TEXT("Warm haze frames the golden-hour marsh"),
                Haze->FogInscatteringLuminance.R > Haze->FogInscatteringLuminance.B && Haze->StartDistance < 16000.f);
        else
            AddError(TEXT("Golden Lion should have horizon fog"));

        Board.SetTerrain(Preset.Terrain, Preset.Field);
        TestTrue(TEXT("Same-sized ordinary fields do not keep the mire geometry"), MireMeshes().IsEmpty());
        TestFalse(TEXT("Same-sized ordinary fields do not keep the iron water"), HasIronWater());
        TestTrue(TEXT("The normal field restores the stock sky"), HasSky(TEXT("M_RegimentSkyDome")) &&
            !HasSky(TEXT("M_RegimentMireSky")));
        if (const auto* Restored = Fog())
            TestEqual(TEXT("The normal field restores its own fog color"), Restored->FogInscatteringLuminance, BaselineHaze);
    }
    World->DestroyWorld(false);
    GEngine->DestroyWorldContext(World);
    return !HasAnyErrors();
}
#endif
