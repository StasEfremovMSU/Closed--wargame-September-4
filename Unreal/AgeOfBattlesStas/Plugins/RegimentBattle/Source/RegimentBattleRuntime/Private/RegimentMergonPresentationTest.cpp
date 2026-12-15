#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "RegimentCommanderProfiles.h"
#include "RegimentMarchBoard.h"
#include "RegimentMissionAuthoring.h"
#include "RegimentMissionScenario.h"

THIRD_PARTY_INCLUDES_START
#include "battle/World.h"
THIRD_PARTY_INCLUDES_END

#include <algorithm>

namespace
{
constexpr auto Flags = EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext |
    EAutomationTestFlags::EngineFilter;
const FGuid TimeCup(0xEAA66B67, 0xD97D4A56, 0x82CEB349, 0x6E834E6F);
const FGuid GoldenLion(0x18627BCD, 0x68974E3C, 0xA25685F0, 0x263244F1);
const FGuid MageCouncil(0x32F313E6, 0x763B4F84, 0xB9AA7FE7, 0xFD806F59);
const FGuid BloodScorpion(0xB853FB46, 0x360E4562, 0x8B0CD063, 0xD14642CB);

TArray<FBox> MeshFootprints(AActor& Owner, FName MeshName)
{
    TArray<FBox> Boxes;
    for (const auto* Component : TInlineComponentArray<UInstancedStaticMeshComponent*>(&Owner))
    {
        const auto* Mesh = Component->GetStaticMesh().Get();
        if (!Mesh || Mesh->GetFName() != MeshName)
            continue;
        for (int32 Index = 0; Index < Component->GetInstanceCount(); ++Index)
        {
            FTransform Transform;
            if (Component->GetInstanceTransform(Index, Transform, true))
                Boxes.Add(Mesh->GetBoundingBox().TransformBy(Transform));
        }
    }
    return Boxes;
}

bool Covers(TConstArrayView<FBox> Footprints, double X, double Y)
{
    return Footprints.ContainsByPredicate([&](const FBox& Bounds)
    {
        return Bounds.IsInsideOrOnXY(FVector(100. * X, 100. * Y, 0.));
    });
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMergonBoardTest, "RegimentBattle.Mergon.BoardScenery", Flags)

bool FRegimentMergonBoardTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    auto* Owner = World->SpawnActor<AActor>();
    {
        FRegimentMarchBoard Board(*Owner, FVector::ZeroVector, false);
        const auto Show = [&](FGuid Id)
        {
            FMissionPreset Preset;
            TestTrue(TEXT("The real authored scenario loads"), RegimentMissionPresets::LoadBuiltIn(Id, Preset));
            Board.SetTerrain(Preset.Terrain, Preset.Field, Preset.Id, Preset.PaintedTerrain);
            return Preset;
        };
        const auto First = Show(MissionFirstEncounterId);
        const auto Woods = MeshFootprints(*Owner, TEXT("WoodEdgeDense"));
        TestTrue(TEXT("A substantial woodland stands on both sides of the column's road"),
            Woods.FilterByPredicate([](const FBox& B) { return B.Max.Y < -500.; }).Num() >= 12 &&
            Woods.FilterByPredicate([](const FBox& B) { return B.Min.Y > 500.; }).Num() >= 12);
        TestFalse(TEXT("The forest mesh leaves the middle of the road clear"), Covers(Woods, -48., 0.));
        Board.SetTerrain(First.Terrain, First.Field);
        TestTrue(TEXT("Switching to an ordinary scenario on the same field removes the woods"),
            MeshFootprints(*Owner, TEXT("WoodEdgeDense")).IsEmpty());
        Board.SetTerrain(First.Terrain, First.Field, First.Id);
        TestEqual(TEXT("Switching back rebuilds the same forest"),
            MeshFootprints(*Owner, TEXT("WoodEdgeDense")).Num(), Woods.Num());

        Show(GoldenLion);
        const auto Walls = MeshFootprints(*Owner, TEXT("FortWallHigh"));
        auto Perimeter = Walls;
        Perimeter.Append(MeshFootprints(*Owner, TEXT("FortTowerHigh")));
        Perimeter.Append(MeshFootprints(*Owner, TEXT("FortTowerHighEnd")));
        Perimeter.Append(MeshFootprints(*Owner, TEXT("FortTowerHighCorner")));
        TestTrue(TEXT("Stone modules render a large continuous western, eastern and side perimeter"),
            Covers(Perimeter, 27., -100.) && Covers(Perimeter, 27., 100.) &&
            Covers(Perimeter, 201., 0.) && Covers(Perimeter, 114., -147.) && Covers(Perimeter, 114., 147.));
        TestTrue(TEXT("Both lips of the gateway are defined by towers"),
            Covers(Perimeter, 32., -24.) && Covers(Perimeter, 32., 24.) &&
            !Covers(Walls, 32., -24.) && !Covers(Walls, 32., 24.));
        const auto OpenLane = [&](double Y) { return !Covers(Perimeter, 27., Y) && !Covers(Perimeter, 32., Y); };
        TestTrue(TEXT("The full gate approach and central courtyard stay open"),
            OpenLane(-14.) && OpenLane(0.) && OpenLane(14.) && !Covers(Perimeter, 120., 0.));

        Show(TimeCup);
        const auto Plinths = MeshFootprints(*Owner, TEXT("FarmPlinth"));
        TestTrue(TEXT("The roadside plinth identifies the reachable part of the clearing"),
            Covers(Plinths, 68., -49.2));
        auto RelicDressing = Plinths;
        RelicDressing.Append(MeshFootprints(*Owner, TEXT("FieldBoulder")));
        TestFalse(TEXT("The relic and its surrounding stones leave the road clear"), RelicDressing.ContainsByPredicate([](const FBox& B)
        {
            return B.Min.X < 7900. && B.Max.X > 3100. && B.Min.Y < -3500. && B.Max.Y > -4500.;
        }));
        TestTrue(TEXT("The relic's chalice bowl rises above the plinth at that objective"),
            MeshFootprints(*Owner, TEXT("Cone")).ContainsByPredicate([](const FBox& B)
            {
                const FVector Center = B.GetCenter();
                return FVector2D(Center.X - 6800., Center.Y + 4920.).SizeSquared() < FMath::Square(20.) &&
                    B.Min.Z >= 100. && B.Max.Z < 280. && B.GetSize().X > 100. && B.GetSize().Z < 120.;
            }));
        Show(MageCouncil);
        TestTrue(TEXT("The cut-off outpost has a visible line-side refuge"),
            MeshFootprints(*Owner, TEXT("Farmhouse")).ContainsByPredicate([](const FBox& B)
            {
                return B.GetCenter().X > 7400. && B.GetCenter().Y > 3400.;
            }));
        Show(BloodScorpion);
        const auto Palisades = MeshFootprints(*Owner, TEXT("TimberRail"));
        TestTrue(TEXT("The camp palisade leaves the through-road open"),
            Covers(Palisades, 24.5, -31.) && Covers(Palisades, 24.5, 28.) && !Covers(Palisades, 24.5, 2.));
        TestTrue(TEXT("The outer camp has a watchtower beyond the breakthrough point"),
            MeshFootprints(*Owner, TEXT("Watchtower")).ContainsByPredicate([](const FBox& B)
            {
                return B.GetCenter().X > 6800. && B.GetCenter().Y > 200.;
            }));
    }
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMergonCommanderTest, "RegimentBattle.Mergon.StoryCommanders", Flags)

bool FRegimentMergonCommanderTest::RunTest(const FString&)
{
    const struct { FGuid Id; int32 Team; const TCHAR* Name; } Fixtures[] = {
        {MissionFirstEncounterId, 0, TEXT("Логнир")},
        {GoldenLion, 0, TEXT("Златоокий Лев")}, {GoldenLion, 1, TEXT("Деккер")},
        {MissionLargeSoLeylId, 1, TEXT("Деккер")}, {MissionSinenaBridgeId, 0, TEXT("Эвиан")},
        {MageCouncil, 0, TEXT("Тиан")}, {BloodScorpion, 0, TEXT("Д’эльдир")}, {BloodScorpion, 1, TEXT("Деккер")},
        {FGuid(0x7E801C0A, 0x1E9941BD, 0x983E0DFE, 0x4DC07B33), 0, TEXT("Наполеон Бонапарт")},
    };
    for (const auto& Fixture : Fixtures)
    {
        FMissionPreset Preset;
        if (!TestTrue(TEXT("Preset loads for the commander HUD"), RegimentMissionPresets::LoadBuiltIn(Fixture.Id, Preset)))
            continue;
        const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
        const auto Created = battle::CreateWorld(Scenario, 42);
        if (!TestTrue(Preset.Name + TEXT(" has a valid hierarchy"), bool(Created) && Scenario.command_setup.has_value()))
            continue;
        const auto& Nodes = Scenario.command_setup->hierarchy.nodes;
        const auto Army = std::ranges::find_if(Nodes, [&](const auto& Node)
        {
            return Node.team == Fixture.Team && Node.level == battle::command::Level::Army;
        });
        if (TestTrue(Preset.Name + TEXT(" has an army commander"), Army != Nodes.end()))
        {
            const auto Card = RegimentCommanderProfiles::Describe(Created.value, Army->commander, Preset.Era.Id);
            TestEqual(Preset.Name + TEXT(" shows the episode commander in the battle HUD"), Card.Name, FString(Fixture.Name));
        }
        TestFalse(Preset.Name + TEXT(" retains its subordinate commanders"), std::ranges::any_of(Nodes, [&](const auto& Node)
        {
            return Node.team == Fixture.Team && Node.level != battle::command::Level::Army &&
                RegimentCommanderProfiles::Describe(Created.value, Node.commander, Preset.Era.Id).Name == Fixture.Name;
        }));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMergonDeploymentPlanTest, "RegimentBattle.Mergon.DeploymentPlan", Flags)

bool FRegimentMergonDeploymentPlanTest::RunTest(const FString&)
{
    const auto LoadPlan = [&](FGuid Id, FMissionPreset& Preset)
    {
        FText Error;
        if (!TestTrue(TEXT("The built-in mission loads"), RegimentMissionPresets::LoadBuiltIn(Id, Preset)))
            return TOptional<FMissionAuthoringPreview>{};
        const auto Preview = BuildMissionAuthoringPreview(Preset, Error);
        TestTrue(Preset.Name + TEXT(" has a tactical deployment plan"), Preview && Preview->bTactical);
        return Preview;
    };
    const auto HasSlot = [](const FMissionAuthoringPreview& Plan, int32 Team, int32 Slot)
    {
        return Plan.Spawns.ContainsByPredicate([&](const FMissionAuthoringSpawn& Spawn)
        {
            return Spawn.Slot == MissionRosterIndex(Team, Slot);
        });
    };

    FMissionPreset Fortress;
    if (const auto Preview = LoadPlan(GoldenLion, Fortress))
    {
        const auto ShowsAt = [&](battle::TerrainFeature Feature, float X, float Y)
        {
            return Preview->Terrain.ContainsByPredicate([&](const battle::Obstacle& Area)
            {
                return Area.feature == Feature && X >= Area.min_x && X <= Area.max_x &&
                    Y >= Area.min_y && Y <= Area.max_y;
            });
        };
        TestTrue(TEXT("The plan shows the road through the gate and from it into the courtyard"),
            ShowsAt(battle::TerrainFeature::Road, 27.f, 0.f) && ShowsAt(battle::TerrainFeature::Road, 120.f, 0.f));
        TestTrue(TEXT("The plan shows the fortified lips and the far wall around an open gateway"),
            ShowsAt(battle::TerrainFeature::Barrier, 27.f, -24.f) && ShowsAt(battle::TerrainFeature::Barrier, 27.f, 24.f) &&
            ShowsAt(battle::TerrainFeature::Barrier, 201.f, 0.f) && !ShowsAt(battle::TerrainFeature::Barrier, 27.f, 0.f));
    }

    FMissionPreset Ford;
    if (const auto Preview = LoadPlan(MissionLargeSoLeylId, Ford))
    {
        for (const int32 Slot : {0, 1, 6, 7})
            TestTrue(FString::Printf(TEXT("The ford briefing plan shows opening slot %d"), Slot), HasSlot(*Preview, 1, Slot));
        constexpr int32 LaterSlots[] = {2, 3, 4, 5, 8, 9, 10, 11};
        for (const int32 Slot : LaterSlots)
            TestFalse(FString::Printf(TEXT("The ford briefing plan leaves future wave slot %d off the field"), Slot),
                HasSlot(*Preview, 1, Slot));
        Ford.Id.Invalidate();
        Ford.HistoricalIdentity.Invalidate();
        Ford.bReadOnlyPreset = false;
        FText Error;
        if (const auto Editable = BuildMissionAuthoringPreview(Ford, Error))
            for (const int32 Slot : LaterSlots)
                TestTrue(FString::Printf(TEXT("Generic mission authoring keeps editable reinforcement slot %d"), Slot),
                    HasSlot(*Editable, 1, Slot));
        else
            AddError(Error.ToString());
    }
    return true;
}

#endif
