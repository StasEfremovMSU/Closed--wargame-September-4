#include "RegimentMedievalKit.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "RegimentMarchBoard.h"
#include "RegimentSceneryKit.h"
#include "UObject/Package.h"

namespace
{
using EarlyModernTerrain = battle::MarchTerrain;
using EarlyModernFeature = battle::TerrainFeature;

bool IsInBufferedArea(const FVector& P, const battle::Obstacle& Area, double Margin)
{
    return P.X >= 100. * Area.min_x - Margin && P.X <= 100. * Area.max_x + Margin &&
        P.Y >= 100. * Area.min_y - Margin && P.Y <= 100. * Area.max_y + Margin;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentEarlyModernLayoutTest, "RegimentBattle.Presentation.EarlyModernKit.Layout",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentEarlyModernLayoutTest::RunTest(const FString&)
{
    using T = EarlyModernTerrain;
    using Feature = EarlyModernFeature;
    struct FSite
    {
        T Terrain;
        const TCHAR* Name;
        battle::MarchField Field;
        const TCHAR* Primary;
        const TCHAR* Secondary;
        bool bSurveyRiver = true;
    };
    constexpr FSite Sites[] = {
        {T::Breitenfeld, TEXT("Breitenfeld"), {790, 510}, TEXT("DryThorn"), TEXT("MeadowTuft")},
        {T::Nordlingen, TEXT("Nordlingen"), {790, 510}, TEXT("ShaleChips"), TEXT("FieldBoulder")},
        {T::Okehazama, TEXT("Okehazama"), {735, 480}, TEXT("HazelShrub"), TEXT("Sedge")},
        {T::Nagashino, TEXT("Nagashino surveyed"), {735, 480}, TEXT("RiverPebbles"), TEXT("Sedge")},
        {T::Nagashino, TEXT("Nagashino fallback"), {735, 480}, TEXT("RiverPebbles"), TEXT("Sedge"), false},
        {T::Sekigahara, TEXT("Sekigahara"), {735, 510}, TEXT("HazelShrub"), TEXT("FieldBoulder")},
        {T::Lutzen, TEXT("Lutzen"), {735, 480}, nullptr, nullptr},
        {T::Mikatagahara, TEXT("Mikatagahara"), {735, 480}, nullptr, nullptr},
        {T::Rocroi, TEXT("Rocroi"), {735, 480}, nullptr, nullptr},
    };
    for (const FSite& Site : Sites)
    {
        const auto Areas = battle::MarchTerrainAreas(Site.Terrain, Site.Field);
        const auto Hill = battle::MarchHill(Site.Terrain, Site.Field);
        const FVector2D Half(100. * Site.Field.HalfWidth(), 100. * Site.Field.HalfHeight());
        const auto Ground = [&](const FVector2D& P)
        {
            return Hill ? 100. * battle::HillHeight(*Hill, {float(P.X / 100.), float(P.Y / 100.), 0.f}) : 0.;
        };
        const auto MakeLayout = [&]
        {
            FRegimentFieldScenery Layout;
            RegimentMedievalKit::DressField(Layout, Site.Terrain, Half, Areas, Ground, Site.bSurveyRiver, false);
            return Layout;
        };
        const auto Layout = MakeLayout();
        const FString Name(Site.Name);
        TestTrue(Name + TEXT(" adds no gameplay cover"), Layout.ScreenCover.empty());
        if (!Site.Primary)
        {
            TestTrue(Name + TEXT(" keeps its existing field"), Layout.Instances.IsEmpty());
            continue;
        }
        TestTrue(Name + TEXT(" has its primary ground detail"), Layout.Instances.Contains(FName(Site.Primary)));
        TestTrue(Name + TEXT(" has its companion ground detail"), Layout.Instances.Contains(FName(Site.Secondary)));
        const auto Repeat = MakeLayout();
        int32 Total = 0;
        bool bGrounded = true, bInside = true, bClear = true, bRepeatable = true, bLocal = true;
        bool bLeft = false, bRight = false;
        for (const auto& Entry : Layout.Instances)
        {
            Total += Entry.Value.Num();
            const auto* Copy = Repeat.Instances.Find(Entry.Key);
            bRepeatable &= Copy && Copy->Num() == Entry.Value.Num();
            for (int32 I = 0; I < Entry.Value.Num(); ++I)
            {
                const FTransform& Instance = Entry.Value[I];
                const FVector P = Instance.GetLocation();
                const FVector2D XY(P.X, P.Y);
                const double Z = Ground(XY);
                bRepeatable &= Copy && Copy->IsValidIndex(I) && Instance.Equals((*Copy)[I]);
                bGrounded &= P.Z <= Z && P.Z > Z - 160.;
                bInside &= FMath::Abs(P.X) < Half.X && FMath::Abs(P.Y) < Half.Y;
                for (const auto& Area : Areas)
                {
                    if (Area.feature == Feature::Road || Area.feature == Feature::River || Area.feature == Feature::Ford)
                        bClear &= !IsInBufferedArea(P, Area, 140.);
                    if (Area.feature == Feature::RedoubtRamp || Area.feature == Feature::RedoubtBank)
                        bClear &= !IsInBufferedArea(P, Area, 1100.);
                    if (Area.feature == Feature::Hedge || Area.feature == Feature::Barrier)
                        bClear &= !IsInBufferedArea(P, Area, 500.);
                }
                if (Site.Terrain == T::Breitenfeld)
                {
                    if (Entry.Key == TEXT("DryThorn"))
                        bLocal &= P.Y < -.38 * Half.Y && P.Y > -.76 * Half.Y;
                    else
                        bLocal &= FMath::Abs(P.Y) > .63 * Half.Y;
                }
                else if (Site.Terrain == T::Nordlingen)
                    bLocal &= P.X > -.18 * Half.X && P.X < .50 * Half.X && P.Z > 90.;
                else if (Site.Terrain == T::Okehazama || Site.Terrain == T::Sekigahara)
                {
                    bLocal &= FMath::Abs(P.Y) > .27 * Half.Y;
                    bLeft |= P.Y < 0.;
                    bRight |= P.Y > 0.;
                }
                else if (Site.Terrain == T::Nagashino)
                {
                    const double Side = P.X < 0. ? -1. : 1.;
                    const double Shore = RegimentSceneryKit::StreamBank(P.Y, Side, Site.bSurveyRiver);
                    bLocal &= Side * (P.X - Shore) > 160. && FMath::Abs(P.X) < 1850.;
                    bLeft |= P.X < 0.;
                    bRight |= P.X > 0.;
                    for (const auto& Ford : battle::MarchCrossingsFor(Site.Terrain))
                        bClear &= FMath::Abs(P.Y - 100. * Ford.y) > 100. * Ford.half_width + 350.;
                }
            }
        }
        TestTrue(Name + TEXT(" detail stays within the intended terrain"), bLocal);
        TestTrue(Name + TEXT(" instances contact the terrain and stay on the board"), bGrounded && bInside);
        TestTrue(Name + TEXT(" roads, crossings and defenses stay clear"), bClear);
        TestTrue(Name + TEXT(" produces the same transforms on reload"), bRepeatable);
        TestTrue(Name + TEXT(" has a bounded decorative population"), Total >= 40 && Total < 450);
        AddInfo(FString::Printf(TEXT("%s decorative instances %d"), Site.Name, Total));
        if (Site.Terrain == T::Okehazama || Site.Terrain == T::Sekigahara || Site.Terrain == T::Nagashino)
            TestTrue(Name + TEXT(" details occur on both sides of the field feature"), bLeft && bRight);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentEarlyModernBoardGuardTest, "RegimentBattle.Presentation.EarlyModernKit.BoardGuard",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentEarlyModernBoardGuardTest::RunTest(const FString&)
{
    constexpr auto Map = EarlyModernTerrain::Breitenfeld;
    constexpr battle::MarchField Field{790, 510};
    const auto CountFieldStubble = [](AActor* Owner)
    {
        int32 Count = 0;
        for (const auto* Component : TInlineComponentArray<UInstancedStaticMeshComponent*>(Owner))
        {
            const UStaticMesh* Mesh = Component->GetStaticMesh();
            if (!Mesh || Mesh->GetFName() != TEXT("DryThorn"))
                continue;
            for (int32 I = 0; I < Component->GetInstanceCount(); ++I)
            {
                FTransform Instance;
                if (Component->GetInstanceTransform(I, Instance, true))
                {
                    const FVector P = Instance.GetLocation();
                    Count += FMath::Abs(P.X) < 39500. && P.Y > -19000. && P.Y < -9600.;
                }
            }
        }
        return Count;
    };
    auto* Package = CreatePackage(TEXT("/Game/Battle/Maps/UEDPIE_77_RegimentField"));
    UWorld* Stock = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, Package);
    Stock->StreamingLevelsPrefix = TEXT("UEDPIE_77_");
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(Stock);
    AActor* StockOwner = Stock->SpawnActor<AActor>();
    {
        FRegimentMarchBoard Board(*StockOwner, FVector::ZeroVector, false);
        Board.SetTerrain(Map, Field);
        const int32 Count = CountFieldStubble(StockOwner);
        TestTrue(TEXT("The stock board installs the field dressing"), Count > 0);
        const battle::Obstacle Paint[] = {{-10.f, 18.f, 10.f, 24.f, false, EarlyModernFeature::PloughedField}};
        Board.SetTerrain(Map, Field, {}, Paint);
        TestEqual(TEXT("Painting the stock board suppresses the field dressing"), CountFieldStubble(StockOwner), 0);
        Board.SetTerrain(Map, Field);
        TestEqual(TEXT("Removing painted strokes restores the field dressing"), CountFieldStubble(StockOwner), Count);
    }
    Stock->DestroyWorld(false);
    GEngine->DestroyWorldContext(Stock);
    UWorld* Custom = UWorld::CreateWorld(EWorldType::Game, false);
    AActor* CustomOwner = Custom->SpawnActor<AActor>();
    {
        FRegimentMarchBoard Board(*CustomOwner, FVector::ZeroVector, false);
        Board.SetTerrain(Map, Field);
        TestEqual(TEXT("The custom-map board suppresses the field dressing"), CountFieldStubble(CustomOwner), 0);
    }
    Custom->DestroyWorld(false);
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentNorthernFieldDressingTest, "RegimentBattle.Presentation.NorthernFieldDressing",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentNorthernFieldDressingTest::RunTest(const FString&)
{
    using T = EarlyModernTerrain;
    using F = EarlyModernFeature;
    struct FSite
    {
        T Terrain;
        battle::MarchField Field;
        FName Primary;
        FName Secondary;
    };
    const FSite Sites[] = {
        {T::Lesnaya, {790, 510}, TEXT("BankWillow"), TEXT("Sedge")},
        {T::Narva, {790, 510}, TEXT("Snowbank"), TEXT("DryThorn")},
        {T::Poltava, {765, 495}, TEXT("MeadowTuft"), TEXT("FieldFlints")},
    };
    auto* Package = CreatePackage(TEXT("/Game/Battle/Maps/UEDPIE_79_RegimentField"));
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, Package);
    World->StreamingLevelsPrefix = TEXT("UEDPIE_79_");
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    AActor* Owner = World->SpawnActor<AActor>();
    {
        FRegimentMarchBoard Board(*Owner, FVector::ZeroVector, false);
        for (const FSite& Site : Sites)
        {
            const auto Areas = battle::MarchTerrainAreas(Site.Terrain, Site.Field);
            const auto Crossings = battle::MarchCrossingsFor(Site.Terrain);
            const auto Collect = [&](FName Name)
            {
                TArray<FTransform> Transforms;
                for (const auto* Component : TInlineComponentArray<UInstancedStaticMeshComponent*>(Owner))
                {
                    if (!Component->GetStaticMesh() || Component->GetStaticMesh()->GetFName() != Name)
                        continue;
                    for (int32 I = 0; I < Component->GetInstanceCount(); ++I)
                    {
                        FTransform Transform;
                        if (!Component->GetInstanceTransform(I, Transform, true))
                            continue;
                        const FVector P = Transform.GetLocation();
                        if (FMath::Abs(P.X) < 100. * Site.Field.HalfWidth() && FMath::Abs(P.Y) < 100. * Site.Field.HalfHeight())
                            Transforms.Add(Transform);
                    }
                }
                return Transforms;
            };
            const FGuid Custom(0x788422DD, 0x9AB54474, 0xA6FB874D, 0x54BD6622);
            Board.SetTerrain(Site.Terrain, Site.Field, Custom);
            const auto BasePrimary = Collect(Site.Primary);
            const auto BaseSecondary = Collect(Site.Secondary);
            const auto BaseCover = Board.GetScreenCover().size();
            Board.SetTerrain(Site.Terrain, Site.Field);
            const FString Map = FString::Printf(TEXT("Northern battlefield %d"), int32(Site.Terrain));
            TestEqual(Map + TEXT(" new dressing contributes no tactical cover"), Board.GetScreenCover().size(), BaseCover);
            for (const auto& [Name, Base] : {std::pair{Site.Primary, &BasePrimary}, std::pair{Site.Secondary, &BaseSecondary}})
            {
                auto Instances = Collect(Name);
                Instances.RemoveAll([&](const FTransform& Instance)
                {
                    return Base->ContainsByPredicate([&](const FTransform& Prior) { return Prior.Equals(Instance); });
                });
                TestTrue(Map + TEXT(" adds bounded clusters of ") + Name.ToString(),
                    Instances.Num() >= 5 && Instances.Num() < 140);
                bool bClear = true;
                for (const FTransform& Instance : Instances)
                {
                    const FVector P = Instance.GetLocation();
                    for (const auto& Area : Areas)
                    {
                        if (Area.feature == F::River || Area.feature == F::RedoubtRamp || Area.feature == F::RedoubtBank ||
                            Area.feature == F::RedoubtFrontBank || Area.feature == F::Barrier || Area.feature == F::Road)
                            bClear &= !IsInBufferedArea(P, Area, Area.feature == F::River && Site.Terrain == T::Lesnaya ? 0. : 120.);
                    }
                    if (Site.Terrain == T::Lesnaya && FMath::Abs(P.X) < 2200.)
                        for (const auto& Ford : Crossings)
                            bClear &= FMath::Abs(P.Y - 100. * Ford.y) > 100. * Ford.half_width + 350.;
                    if (Site.Terrain == T::Poltava && P.X < -.27 * 100. * Site.Field.HalfWidth())
                        bClear &= FMath::Abs(P.Y + .077 * 100. * Site.Field.HalfHeight()) > 550.;
                }
                TestTrue(Map + TEXT(" keeps water, roads and fortifications clear"), bClear);
            }
            if (Site.Terrain == T::Lesnaya)
            {
                const auto Sparse = Collect(TEXT("WoodEdgeSparse"));
                const auto Dense = Collect(TEXT("WoodEdgeDense"));
                const auto Open = Collect(TEXT("WoodEdgeOpening"));
                for (const auto& Area : Areas)
                    if (Area.feature == F::Forest)
                        TestTrue(TEXT("The stock board renders each Lesnaya woodland"),
                            Sparse.ContainsByPredicate([&](const FTransform& Tree) { return IsInBufferedArea(Tree.GetLocation(), Area, 0.); }) ||
                            Dense.ContainsByPredicate([&](const FTransform& Tree) { return IsInBufferedArea(Tree.GetLocation(), Area, 0.); }) ||
                            Open.ContainsByPredicate([&](const FTransform& Tree) { return IsInBufferedArea(Tree.GetLocation(), Area, 0.); }));
            }
        }
    }
    World->DestroyWorld(false);
    GEngine->DestroyWorldContext(World);
    return !HasAnyErrors();
}
#endif
