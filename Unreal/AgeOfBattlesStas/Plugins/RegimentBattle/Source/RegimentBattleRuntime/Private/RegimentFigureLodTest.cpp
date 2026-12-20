#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentFigureLod.h"
#include "RegimentFigureAppearance.h"
#include "Materials/MaterialInterface.h"
#include "RegimentFallenPresentation.h"
#include "RegimentFallenArchive.h"
#include "RegimentAncientFigures.h"
#include "RegimentInstanceUpdates.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/ScopeExit.h"
#include "StaticMeshResources.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFallenArchiveTest, "RegimentBattle.Presentation.PersistentFallen",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFallenArchiveTest::RunTest(const FString&)
{
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("A world for real instance components"), World))
        return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* Owner = World->SpawnActor<AActor>();
    if (!TestNotNull(TEXT("A battlefield actor owns the batches"), Owner))
        return false;
    auto* Root = NewObject<USceneComponent>(Owner);
    Owner->SetRootComponent(Root);
    Root->RegisterComponent();
    ON_SCOPE_EXIT { Root->DestroyComponent(); };

    FRegimentFallenArchive Archive;
    ON_SCOPE_EXIT { Archive.Destroy(); };
    constexpr int32 Losses = 6000;
    for (int32 Index = 0; Index < Losses; ++Index)
        Archive.Add({200. * (Index % 100), 200. * (Index / 100), 40.}, .4 * Index,
            Index % 2, Index % 5 == 0);
    Archive.Present(*Owner, nullptr, nullptr, nullptr);
    TestEqual(TEXT("Off archives casualties without allocating corpse instances"), Archive.RenderedCount(), 0);
    TestEqual(TEXT("Old casualties can be recovered when switching the mode on"), Archive.Count(), Losses);
    Archive.SetEnabled(true);
    Archive.Present(*Owner, nullptr, nullptr, nullptr);
    TestEqual(TEXT("Every mass-casualty silhouette gets a real instance"), Archive.RenderedCount(), Losses);

    TArray<UInstancedStaticMeshComponent*> Batches;
    Owner->GetComponents(Batches);
    TestEqual(TEXT("The load is only four shared corpse components"), Batches.Num(), 4);
    for (const auto* Batch : Batches)
    {
        const auto* Mesh = Batch->GetStaticMesh().Get();
        if (TestNotNull(TEXT("A real static corpse mesh backs each batch"), Mesh))
        {
            TestEqual(TEXT("The persistent figure has a lower detail mesh"), Mesh->GetNumLODs(), 2);
            TestTrue(TEXT("Distant bodies are cheap"), Mesh->GetNumTriangles(1) <= 400 &&
                Mesh->GetNumTriangles(1) < Mesh->GetNumTriangles(0));
        }
        TestFalse(TEXT("The corpse components have no tick"), Batch->IsComponentTickEnabled());
        TestEqual(TEXT("Corpses do not collide"), Batch->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
    }
    Archive.SetEnabled(false);
    TestEqual(TEXT("Toggling off hides existing bodies immediately"), Archive.RenderedCount(), 0);
    Archive.Add({145., 235., 40.}, 0., 0, false);
    Archive.SetEnabled(true);
    Archive.Present(*Owner, nullptr, nullptr, nullptr);
    Archive.Present(*Owner, nullptr, nullptr, nullptr);
    TestEqual(TEXT("Old and new bodies are visible exactly once"), Archive.RenderedCount(), Losses + 1);
    using S = ERegimentHistoricalFigure;
    Archive.Add({200, 200, 0}, 0, 0, false, FVector::UpVector, 10001, S::CrownIllusionMage);
    Archive.Add({220, 200, 0}, 0, 0, false, FVector::UpVector, 10002, S::GraveSword);
    Archive.Present(*Owner, nullptr, nullptr, nullptr);
    Batches.Reset();
    Owner->GetComponents(Batches);
    TestEqual(TEXT("Mage and skeleton keep separate authored silhouettes on the same side"), Batches.Num(), 6);
    TestTrue(TEXT("Archived mage retains yellow robes in a muted palette"),
        BuildRegimentArchivedFallen(false, S::CrownIllusionMage).bFaded &&
        BuildRegimentArchivedFallen(false, S::CrownIllusionMage).Parts.ContainsByPredicate([](const auto& Piece)
        {
            return Piece.Material == ERegimentAncientMaterial::SunYellow;
        }));
    Archive.Remove(10002);
    TestEqual(TEXT("Raising a skeleton removes only its original corpse"), Archive.RenderedCount(), Losses + 2);
    Archive.Destroy();
    TestEqual(TEXT("Restart discards the old battlefield's losses"), Archive.Count(), 0);
    TestEqual(TEXT("Restart releases all instances"), Archive.RenderedCount(), 0);

    auto* Parts = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/Battle/Materials/M_RegimentFigureParts.M_RegimentFigureParts"));
    if (!TestNotNull(TEXT("Living figure material"), Parts))
        return false;
    Archive.SetEnabled(true);
    for (uint64 Id = 1; Id <= 12; ++Id)
        Archive.Add({200. * Id, 0., 0.}, 0., 0, true, FVector::UpVector, Id, S::SengokuCavalry);
    Archive.Present(*Owner, nullptr, nullptr, nullptr, Parts);
    Archive.Remove(3);
    Archive.Add({2600., 0., 0.}, 0., 0, true, FVector::UpVector, 13, S::CrownRider);
    Archive.Present(*Owner, nullptr, nullptr, nullptr, Parts);
    Batches.Reset();
    Owner->GetComponents(Batches);
    if (!TestEqual(TEXT("A herd shares one component after a swap and append"), Batches.Num(), 1))
        return false;
    const auto* Horses = Batches[0];
    const auto& Data = Horses->PerInstanceSMCustomData;
    if (!TestEqual(TEXT("Each archived horse has its own material inputs"), Data.Num(), 12 * RegimentFigurePartDataCount))
        return false;
    TestEqual(TEXT("Only the horse coat uses instance tint"), Horses->GetMaterials().FilterByPredicate(
        [Parts](const auto& Material) { return Material == Parts; }).Num(), 1);
    TSet<FColor> Colors;
    for (int32 Index = 0; Index < 12; ++Index)
    {
        FTransform Pose;
        if (!TestTrue(TEXT("Horse still present"), Horses->GetInstanceTransform(Index, Pose, true)))
            return false;
        const uint64 Id = FMath::RoundToInt(Pose.GetLocation().X / 200.);
        const auto* Part = &Data[Index * RegimentFigurePartDataCount];
        const FLinearColor Actual(Part[0], Part[1], Part[2]);
        Colors.Add(Actual.ToFColorSRGB());
        TestTrue(TEXT("Fall retains this live horse's coat and surface"),
            Id != 3 && Actual.Equals(RegimentFigureAppearance(Id).Coat.Body) &&
            Part[3] == float(ERegimentFigureSurface::Leather));
    }
    TestTrue(TEXT("Herd has multiple coats"), Colors.Num() >= 3);
    using M = ERegimentAncientMaterial;
    const auto Mounted = BuildRegimentArchivedFallen(true, S::SengokuCavalry);
    const auto HorseParts = Mounted.Parts.FilterByPredicate([](const auto& Part) { return Part.Material == M::Bay; });
    TestTrue(TEXT("Torso, neck, head and legs share coat while rider and saddle stay separate"),
        HorseParts.Num() == 7 && Mounted.Parts.ContainsByPredicate([](const auto& Part) { return Part.Material == M::Leather; }) &&
        Mounted.Parts.ContainsByPredicate([](const auto& Part) { return Part.Material == M::Hide; }));
    for (const auto Style : {S::CamelRider, S::OrcRider, S::ElfRider, S::GraveRider})
        TestFalse(TEXT("Other mounts keep their authored surface"), BuildRegimentArchivedFallen(true, Style)
            .Parts.ContainsByPredicate([](const auto& Part) { return Part.Material == M::Bay; }));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFigureLodBudgetTest, "RegimentBattle.Presentation.FigureBudget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFigureLodBudgetTest::RunTest(const FString& Parameters)
{
    TArray<FRegimentLodCandidate> Candidates;
    for (uint64 Id = 1; Id <= 10000; ++Id)
        Candidates.Add({Id, double(Id), false, Id == 10000
            ? ERegimentLodPriority::Controlled : ERegimentLodPriority::Troop});
    TSet<uint64> Rich;
    SelectRegimentRichFigures(Candidates, 160, 12, Rich);
    TestEqual(TEXT("A busy frame queues only the configured promotions"), Rich.Num(), 12);
    TestTrue(TEXT("The controlled figure takes priority at any distance"), Rich.Contains(10000));
    TestTrue(TEXT("The closest visible fighter is selected"), Rich.Contains(1));
    TestFalse(TEXT("A farther figure waits until a later frame"), Rich.Contains(12));

    for (auto& Candidate : Candidates)
        Candidate.bAlreadyRich = Candidate.Id <= 160;
    SelectRegimentRichFigures(Candidates, 160, 12, Rich);
    TestEqual(TEXT("Existing meshes and promotions share one bounded budget"), Rich.Num(), 160);
    TestFalse(TEXT("The farthest retained figure yields to the controlled one"), Rich.Contains(160));

    Candidates = {{1, 100.0, false}, {2, 106.0, true}};
    SelectRegimentRichFigures(Candidates, 1, 1, Rich);
    TestTrue(TEXT("A marginally closer new figure does not displace a retained mesh"), Rich.Contains(2));

    Candidates = {
        {1, 10.0, true}, {2, 5000.0, false, ERegimentLodPriority::Rank},
        {3, 20000.0, false, ERegimentLodPriority::Command},
        {4, 40000.0, false, ERegimentLodPriority::Escort},
        {5, 60000.0, false, ERegimentLodPriority::Controlled}};
    SelectRegimentRichFigures(Candidates, 4, 3, Rich);
    TestTrue(TEXT("Selected officer, escort and commanding officer get the first promotions"),
        Rich.Contains(3) && Rich.Contains(4) && Rich.Contains(5));
    TestTrue(TEXT("The retained troop fills the remaining budget on this frame"), Rich.Contains(1));
    SelectRegimentRichFigures(Candidates, 4, 4, Rich);
    TestTrue(TEXT("Visible staff can take a slot even beyond closer retained infantry"),
        Rich.Contains(2) && !Rich.Contains(1));
    TestTrue(TEXT("Detail presets change the range without altering the default"),
        RegimentDetailScale(0) == .6 && RegimentDetailScale(1) == 1. &&
        RegimentDetailScale(2) == 1.5 && RegimentDetailScale(3) == 2. && RegimentDetailScale(99) == 1.);
    TestTrue(TEXT("Command figures remain eligible beyond the infantry range"),
        RegimentRichFigureDistance(10000, ERegimentLodPriority::Command) >
        RegimentRichFigureDistance(10000, ERegimentLodPriority::Troop));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentInstanceUpdatesTest, "RegimentBattle.Presentation.InstanceUpdates",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentInstanceUpdatesTest::RunTest(const FString& Parameters)
{
    const TArray<FTransform> Previous{
        FTransform(FVector(10, 0, 0)), FTransform(FVector(20, 0, 0)),
        FTransform(FVector(30, 0, 0)), FTransform(FVector(40, 0, 0))};
    TArray<FTransform> Next = Previous;
    TestEqual(TEXT("Stationary figures do not need instance updates"),
        RegimentChangedInstances(Previous, Next).Count, 0);
    Next[1].SetTranslation(FVector(20, 0, .000001));
    auto Range = RegimentChangedInstances(Previous, Next);
    TestEqual(TEXT("Even a small move is sent to the renderer"), Range.First, 1);
    TestEqual(TEXT("The stationary prefix and suffix are skipped"), Range.Count, 1);
    Next[3].SetRotation(FQuat(FVector::UpVector, .5));
    Range = RegimentChangedInstances(Previous, Next);
    TestEqual(TEXT("A later change extends the update to the end"), Range.Count, 3);
    Next = Previous;
    Next.Pop();
    TestEqual(TEXT("Shrinking a batch leaves the common instances clean"),
        RegimentChangedInstances(Previous, Next).Count, 0);
    Next = Previous;
    Next.Add(FTransform(FVector(50, 0, 0)));
    TestEqual(TEXT("New instances are separate from changing the existing instances"),
        RegimentChangedInstances(Previous, Next).Count, 0);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFallenRetentionTest, "RegimentBattle.Presentation.FallenRetention",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFallenRetentionTest::RunTest(const FString&)
{
    FRegimentFallenProxies Fallen;
    TestFalse(TEXT("Empty pool never updates the mesh"), Fallen.TakeChanges(0.0));
    const FVector Hit(400, 22, 10);
    FRegimentFallenProxy Infantry{Hit};
    Infantry.Pieces.Add({nullptr, FTransform(Hit), FLinearColor::Red});
    Fallen.Add(MoveTemp(Infantry), 10);
    TestTrue(TEXT("Adding a body submits presentation once"), Fallen.TakeChanges(10.0));
    if (TestFalse(TEXT("Eight-second lifetime keeps the corpse at seven seconds"), Fallen.TakeChanges(150.0)))
        TestEqual(TEXT("Body is still at the corresponding casualty position"), Fallen.GetBodies().First().Location, Hit);
    TestTrue(TEXT("Body is removed at eight seconds"), Fallen.TakeChanges(170.0));
    TestTrue(TEXT("Expired bodies free render slots"), Fallen.GetBodies().IsEmpty());

    for (int32 Index = 0; Index <= FRegimentFallenProxies::MaxBodies; ++Index)
    {
        FRegimentFallenProxy Cavalry{FVector(Index, 0, 0)};
        Cavalry.Pieces.Add({nullptr, FTransform(Cavalry.Location), FLinearColor::Red});
        Cavalry.Pieces.Add({nullptr, FTransform(Cavalry.Location + FVector(0, -85, 0)), FLinearColor::Green});
        Fallen.Add(MoveTemp(Cavalry), 180);
    }
    TestEqual(TEXT("Burst has a fixed upper bound"), Fallen.GetBodies().Num(), FRegimentFallenProxies::MaxBodies);
    TestEqual(TEXT("Burst replaces the oldest body"), Fallen.GetBodies().First().Location.X, 1.0);
    TestEqual(TEXT("The corpse retains its matching separately placed mount"), Fallen.GetBodies().First().Pieces.Num(), 2);
    TestEqual(TEXT("Retained parts keep their colors"), Fallen.GetBodies().First().Pieces[1].Tint, FLinearColor::Green);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFallenSilhouetteTest, "RegimentBattle.Presentation.FallenSilhouettes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFallenSilhouetteTest::RunTest(const FString&)
{
    using H = ERegimentHistoricalFigure;
    using F = ERegimentAncientFeature;
    using M = ERegimentAncientMaterial;
    const auto Default = BuildRegimentFallenBody(H::None);
    TestTrue(TEXT("A fallback casualty has a head, hands and separate articulated limbs"),
        Default.Parts.Num() >= 10 && Default.Parts.ContainsByPredicate([](const auto& Part)
        {
            return Part.Material == M::Hide;
        }));
    const auto Samurai = BuildRegimentFallenBody(H::SengokuCavalry);
    TestTrue(TEXT("A dismounted samurai keeps the kabuto, armor and skirt details"),
        Samurai.Count(F::Kabuto) == 1 && Samurai.Count(F::Sode) == 2 && Samurai.Count(F::Lamellar) >= 2);
    TestEqual(TEXT("The rider and horse can fall independently"), Samurai.Count(F::Horse), 0);
    const auto Horse = BuildRegimentFallenMount(H::SengokuCavalry);
    TestEqual(TEXT("A fallen historical mount keeps its horse silhouette"), Horse.Count(F::Horse), 1);
    const auto Pikeman = BuildRegimentFallenBody(H::Sarissa);
    const auto Pike = BuildRegimentFallenEquipment(ERegimentFallenEquipment::Polearm);
    TestTrue(TEXT("The dropped pike has a long shaft and distinguishable point"),
        Pike.Bounds.GetSize().Z > 220 && Pike.Parts.Num() >= 2);
    const FVector Grade(2100, -380, 128);
    const auto Pose = RegimentGroundedFallenPose(Pikeman.Bounds, Grade,
        FQuat(FVector::RightVector, FMath::DegreesToRadians(88.0)), FVector(1.0));
    const FBox Settled = Pikeman.Bounds.TransformBy(Pose);
    TestTrue(TEXT("A casualty lies horizontally at the casualty's terrain level"),
        FMath::IsNearlyEqual(Settled.Min.Z, Grade.Z + 2.0, .01) &&
        Settled.GetSize().X > Settled.GetSize().Z * 2.0);
    const FVector Normal = FVector(-.23, .11, 1.).GetSafeNormal();
    const FQuat Prone(FVector::RightVector, HALF_PI);
    const auto SlopedPose = RegimentGroundedFallenPose(Pikeman.Bounds, Grade, Prone, FVector::OneVector, Normal);
    TestTrue(TEXT("The fallen body's long axis follows the slope"),
        FMath::Abs(FVector::DotProduct(SlopedPose.GetRotation().GetAxisZ(), Normal)) < .001);
    const FQuat Flatten = FQuat::FindBetweenNormals(Normal, FVector::UpVector);
    const FTransform LevelPose(Flatten * SlopedPose.GetRotation(), Flatten.RotateVector(SlopedPose.GetLocation() - Grade));
    TestTrue(TEXT("The lowest point touches the local sloping plane"),
        FMath::IsNearlyEqual(Pikeman.Bounds.TransformBy(LevelPose).Min.Z, 2., .01));
    return !HasAnyErrors();
}

#endif
