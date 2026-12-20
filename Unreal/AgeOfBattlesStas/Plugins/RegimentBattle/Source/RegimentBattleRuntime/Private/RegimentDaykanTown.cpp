#include "RegimentDaykanTown.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/Level.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"

namespace RegimentDaykanTown
{
namespace
{
// Sizes and centres in local cm from BattleScenery/Source/field_models.py, building('House').
// Both elevations carry a door and two windows. The separate roof begins at 365 cm.
void AddTrim(const FTransform& House, TArray<FTransform>& Wood, TArray<FTransform>& Stone)
{
    auto Block = [&House](TArray<FTransform>& Batch, FVector Centre, FVector Size, double Roll = 0.)
    {
        Batch.Emplace(House.GetRotation() * FRotator(0., 0., Roll).Quaternion(),
            House.TransformPosition(Centre), House.GetScale3D() * Size / 100.);
    };
    for (double Side : {-1., 1.})
    {
        Block(Wood, {0., Side * 225., 354.}, {634., 16., 21.});
        Block(Wood, {Side * 311., 0., 354.}, {13., 445., 21.});
        Block(Stone, {0., Side * 225., 206.}, {131., 28., 22.});
        for (double Sign : {-1., 1.})
        {
            // Knee braces on the blind ends and upright corner posts.
            Block(Wood, {Side * 311., Sign * 155., 295.}, {11., 13., 153.}, Sign * 45.);
            Block(Wood, {Side * 307., Sign * 218., 193.}, {16., 19., 305.});
            const double X = Sign * 200.;
            Block(Stone, {X, Side * 225., 233.}, {122., 26., 18.});
            // Two straps across the timber infill, proud of the existing centre stile.
            for (double Z : {141., 201.})
                Block(Wood, {X, Side * 236., Z}, {84., 10., 8.});
        }
    }
}

void InstallBatch(AActor& Owner, UStaticMesh* Cube, UMaterialInterface* Material, const TArray<FTransform>& Blocks)
{
    auto* Batch = NewObject<UInstancedStaticMeshComponent>(&Owner, NAME_None, RF_Transient);
    Batch->SetMobility(Owner.GetRootComponent()->GetMobility());
    Batch->SetCanEverAffectNavigation(false);
    Batch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Batch->SetStaticMesh(Cube);
    Batch->SetMaterial(0, Material);
    // Do not inherit the anchor house's nonuniform height when batching other buildings.
    Batch->SetAbsolute(false, false, true);
    Batch->SetupAttachment(Owner.GetRootComponent());
    Owner.AddInstanceComponent(Batch);
    Batch->RegisterComponent();
    Batch->AddInstances(Blocks, false, true, false);
}
}

void DressHouses(ULevel& Level)
{
    auto* House = LoadObject<UStaticMesh>(nullptr, TEXT("/BattleScenery/Meshes/Farmhouse.Farmhouse"));
    auto* Ashlar = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/BattleScenery/Meshes/AntiqueFortress/Materials/M_FortAshlar.M_FortAshlar"));
    auto* Limestone = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/BattleScenery/Meshes/AntiqueFortress/Materials/M_FortLimestone.M_FortLimestone"));
    auto* Cedar = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/BattleScenery/Meshes/AntiqueFortress/Materials/M_FortCedar.M_FortCedar"));
    auto* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!House || !Ashlar || !Limestone || !Cedar || !Cube)
        return;

    // FBX reimports can leave stale slots. Resolve by the mesh's original materials.
    int32 Wall = INDEX_NONE, Pane = INDEX_NONE;
    UMaterialInterface* Timber = nullptr;
    for (int32 Slot = 0; Slot < House->GetStaticMaterials().Num(); ++Slot)
    {
        auto* Material = House->GetMaterial(Slot);
        const FName Name = Material ? Material->GetFName() : NAME_None;
        if (Name == TEXT("MI_Field_Plaster"))
            Wall = Slot;
        else if (Name == TEXT("MI_Field_Glass"))
            Pane = Slot;
        else if (Name == TEXT("MI_Field_Timber"))
            Timber = Material;
    }
    if (Wall == INDEX_NONE || Pane == INDEX_NONE || !Timber)
        return;

    TArray<FTransform> Wood, Stone;
    AStaticMeshActor* Anchor = nullptr;
    for (AActor* Actor : Level.Actors)
    {
        auto* Building = Cast<AStaticMeshActor>(Actor);
        if (!Building || Building->GetStaticMeshComponent()->GetStaticMesh() != House)
            continue;
        auto* Body = Building->GetStaticMeshComponent();
        // UV0 projects 2.8 metres per tile, giving eight 35 cm ashlar courses.
        const bool bPale = Body->GetComponentScale().Z > 1.08;
        Body->SetMaterial(Wall, bPale ? Limestone : Ashlar);
        Body->SetMaterial(Pane, Timber);
        AddTrim(Body->GetComponentTransform(), Wood, Stone);
        Anchor = Building;
    }
    // Both batches unload with the streamed town, independent of the persistent board.
    if (Anchor)
    {
        InstallBatch(*Anchor, Cube, Cedar, Wood);
        InstallBatch(*Anchor, Cube, Limestone, Stone);
    }
}
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDaykanTownTest, "RegimentBattle.Presentation.DaykanTown",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDaykanTownTest::RunTest(const FString&)
{
    auto* House = LoadObject<UStaticMesh>(nullptr, TEXT("/BattleScenery/Meshes/Farmhouse.Farmhouse"));
    if (!TestNotNull(TEXT("Authored house"), House))
        return false;
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Actor = World->SpawnActor<AStaticMeshActor>(FVector(1000., 2000., 10.), FRotator(0., 90., 0.));
    auto* Body = Actor->GetStaticMeshComponent();
    Body->SetMobility(EComponentMobility::Movable);
    Body->SetStaticMesh(House);
    Actor->SetActorScale3D(FVector(1., 1., 1.12));
    RegimentDaykanTown::DressHouses(*Actor->GetLevel());

    int32 Changed = 0;
    for (int32 Slot = 0; Slot < Body->GetNumMaterials(); ++Slot)
    {
        const FString Original = GetNameSafe(House->GetMaterial(Slot));
        const FString Local = GetNameSafe(Body->GetMaterial(Slot));
        if (Original == TEXT("MI_Field_Plaster"))
        {
            TestTrue(TEXT("Daykan masonry"), Local == TEXT("M_FortAshlar") || Local == TEXT("M_FortLimestone"));
            ++Changed;
        }
        else if (Original == TEXT("MI_Field_Glass"))
        {
            TestEqual(TEXT("Opaque shutters"), Local, FString(TEXT("MI_Field_Timber")));
            ++Changed;
        }
        else
            TestEqual(TEXT("Other materials retained"), Local, Original);
    }
    TestEqual(TEXT("Shared asset still contains its plaster and glass"), Changed, 2);
    TInlineComponentArray<UInstancedStaticMeshComponent*> Trim(Actor);
    TestEqual(TEXT("Wood and stone batches"), Trim.Num(), 2);
    for (const auto* Batch : Trim)
    {
        TestTrue(TEXT("Decoration only"), Batch->GetCollisionEnabled() == ECollisionEnabled::NoCollision &&
            !Batch->CanEverAffectNavigation());
        FTransform First = FTransform::Identity;
        TestTrue(TEXT("Trim has instances"), Batch->GetInstanceTransform(0, First, true));
        const FVector Centre = Body->GetComponentTransform().InverseTransformPosition(First.GetLocation());
        TestTrue(TEXT("Trim follows the transformed building"), Centre.Equals(FVector(0., -225., 354.), .1) ||
            Centre.Equals(FVector(0., -225., 206.), .1));
    }
    World->DestroyWorld(false);
    return !HasAnyErrors();
}
#endif
