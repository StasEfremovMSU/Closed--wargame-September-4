#include "RegimentRingMapScenery.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentLargeRingMapSceneryTest, "RegimentBattle.Presentation.LargeRingMapScenery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentLargeRingMapSceneryTest::RunTest(const FString&)
{
    using T = battle::MarchTerrain;
    struct FCase
    {
        const TCHAR* Guid;
        T Terrain;
        FVector2D Half;
        FName Landmark;
    };
    const FCase Cases[] = {
        {TEXT("e4825577-f3ab-44c2-a52a-7933c6c2fdea"), T::River, {9500., 6600.}, TEXT("RoyalCastle/TowerRound")},
        {TEXT("b3cb25e2-2256-4b69-862d-3f2f92ac5e03"), T::River, {10800., 7500.}, TEXT("RiverBluff")},
        {TEXT("6afe0f7c-ee7f-4aa1-bcf6-fd712ff0965a"), T::ThirdOutpost, {15300., 10800.}, TEXT("WallBreach")},
        {TEXT("8cccaf88-3c5d-4d98-9ccd-bb9fa470c8be"), T::OpenField, {12600., 7800.}, TEXT("CliffCorner")},
        {TEXT("b5c9ec60-bf99-4a52-a1a2-39b4064f7247"), T::Hill, {10500., 7200.}, TEXT("Watchtower")},
        {TEXT("d2ae7844-cde4-473a-bcaf-cb43b8a3fd76"), T::StoneWalls, {10800., 7200.}, TEXT("Farmhouse")},
    };
    for (const FCase& Case : Cases)
    {
        FGuid Mission;
        FGuid::Parse(Case.Guid, Mission);
        const auto Site = RegimentRingMapSceneryFor(Mission, Case.Terrain);
        FRegimentFieldScenery Field, Exterior, Original;
        AddRegimentRingFieldScenery(Field, Site, Case.Terrain);
        AddRegimentRingExteriorScenery(Exterior, Site, Case.Half, [](const FVector2D&) { return 0.; });
        AddRegimentRingExteriorScenery(Original, RegimentRingMapSceneryFor({}, Case.Terrain), Case.Half,
            [](const FVector2D&) { return 0.; });
        TestTrue(TEXT("A field variant places its named scenery landmark"), Exterior.Instances.Contains(Case.Landmark));
        if (Site == ERegimentRingMapScenery::CopperRoad || Site == ERegimentRingMapScenery::WatchHill)
        {
            TestTrue(TEXT("A settlement has the Daykan windmill and houses"),
                Exterior.Instances.Contains(TEXT("Windmill")) && Exterior.Instances.Contains(TEXT("Farmhouse")));
            const auto* Stalls = Exterior.Instances.Find(TEXT("CastleTown/Art/MarketBooth"));
            TestTrue(TEXT("The settlement has a group of authored market stalls"), Stalls && Stalls->Num() >= 3);
        }
        if (Site == ERegimentRingMapScenery::SaltPillars)
        {
            const auto* Salt = LoadObject<UMaterialInterface>(nullptr,
                TEXT("/Game/Battle/Materials/Terrain/M_RegimentSaltCrust.M_RegimentSaltCrust"));
            TestNotNull(TEXT("Salt Pillars has a ground material asset"), Salt);
        }
        TestTrue(TEXT("Ordinary missions using the same terrain have no added site"), Original.Instances.IsEmpty());
        TestTrue(TEXT("A layout from a different terrain, including Daykan, is rejected"),
            RegimentRingMapSceneryFor(Mission, T::EasternDaykan) == ERegimentRingMapScenery::None);
        TestTrue(TEXT("Landmarks do not add tactical concealment"), Field.ScreenCover.empty() && Exterior.ScreenCover.empty());

        for (const auto* Layout : {&Exterior, &Field})
            for (const auto& Entry : Layout->Instances)
            {
                const FString Name = Entry.Key.ToString();
                const FString Object = FPaths::GetCleanFilename(Name);
                const TCHAR* Folder = Name.StartsWith(TEXT("CastleTown/")) ? TEXT("Maps") : TEXT("Meshes");
                const FString Path = FString::Printf(TEXT("/BattleScenery/%s/%s.%s"), Folder, *Name, *Object);
                const auto* Mesh = LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn);
                if (!TestNotNull(*Path, Mesh))
                    continue;
                for (const auto& Transform : Entry.Value)
                {
                    const FBox ModelBounds = Mesh->GetBoundingBox().TransformBy(Transform.ToMatrixWithScale());
                    if (Layout == &Exterior)
                    {
                        TestTrue(TEXT("Exterior landmark bounds clear the playable rectangle"),
                            ModelBounds.Min.X >= Case.Half.X || ModelBounds.Max.X <= -Case.Half.X ||
                            ModelBounds.Min.Y >= Case.Half.Y || ModelBounds.Max.Y <= -Case.Half.Y);
                    }
                    else
                    {
                        const double Bank = 100. * battle::MarchRiverHalfWidth;
                        TestTrue(TEXT("In-channel accents stay inside the river banks"),
                            ModelBounds.Min.X >= -Bank && ModelBounds.Max.X <= Bank);
                        for (const auto& Opening : battle::MarchCrossingsFor(Case.Terrain))
                            TestTrue(TEXT("In-channel accents leave every crossing clear"),
                                ModelBounds.Max.Y < 100. * (Opening.y - Opening.half_width) ||
                                ModelBounds.Min.Y > 100. * (Opening.y + Opening.half_width));
                    }
                }
            }
    }
    return true;
}
#endif
