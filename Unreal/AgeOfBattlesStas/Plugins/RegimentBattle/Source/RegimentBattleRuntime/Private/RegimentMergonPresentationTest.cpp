#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/AllOf.h"
#include "Algo/Count.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "RegimentCommanderProfiles.h"
#include "RegimentGameModules.h"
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

constexpr double FortressScale = 1.10;

FVector2D FortressPoint(FVector2D Plan)
{
    return FVector2D(18.95, 0.) + (Plan - FVector2D(18.95, 0.)) * FortressScale;
}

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

bool UsesStone(const UMaterialInterface* Material, FName Replacement)
{
    const auto* Override = Cast<UMaterialInstanceDynamic>(Material);
    return Override && Override->Parent && Override->Parent->GetFName() == Replacement;
}

bool Covers(TConstArrayView<FBox> Footprints, double X, double Y)
{
    return Footprints.ContainsByPredicate([&](const FBox& Bounds)
    {
        return Bounds.IsInsideOrOnXY(FVector(100. * X, 100. * Y, 0.));
    });
}

TOptional<double> RenderedGroundHeight(AActor& Owner, FVector2D At, bool bSoilOnly = false, bool bWaterOnly = false)
{
    TOptional<double> Highest;
    for (auto* Surface : TInlineComponentArray<UDynamicMeshComponent*>(&Owner))
    {
        if (Surface->ComponentHasTag(TEXT("MireSedge")) || Surface->ComponentHasTag(TEXT("MireDeadwood")) ||
            Surface->ComponentHasTag(TEXT("MirePools")))
            continue;
        UTexture* Atlas = nullptr;
        const auto* Material = Surface->GetMaterial(0);
        FLinearColor Flow;
        if (bWaterOnly && (!Material || !Material->GetVectorParameterValue(
                FMaterialParameterInfo(TEXT("FlowDirection")), Flow)))
            continue;
        if (bSoilOnly && (!Material || !Material->GetTextureParameterValue(
                FMaterialParameterInfo(TEXT("SurveyAtlas")), Atlas) || !Atlas))
            continue;
        Surface->GetDynamicMesh()->ProcessMesh([&](const UE::Geometry::FDynamicMesh3& Mesh)
        {
            if (Mesh.TriangleCount() == 0)
                return;
            const UE::Geometry::FDynamicMeshAABBTree3 Tree(&Mesh, true);
            double Distance = 0.;
            int32 Face = INDEX_NONE;
            if (Tree.FindNearestHitTriangle(FRay3d(FVector(100. * At, 5000.), -FVector::UpVector),
                    Distance, Face) && (!Highest || 5000. - Distance > *Highest))
                Highest = 5000. - Distance;
        });
    }
    return Highest;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMergonBoardTest, "RegimentBattle.Mergon.BoardScenery", Flags)

bool FRegimentMergonBoardTest::RunTest(const FString&)
{
    const auto Menu = RegimentGameModules::PlayablePresets(MagicalMedievalEraId, FString{});
    const auto* Item = Menu.FindByPredicate([](const auto& Entry) { return Entry.Id == GoldenLion; });
    FMissionPreset Preset;
    FText Error;
    if (!TestTrue(TEXT("The campaign menu opens the existing Golden Lion battle"), Item &&
            RegimentGameModules::LoadPlayable(MagicalMedievalEraId, FString{}, *Item, Preset, Error)))
        return false;
    TestTrue(TEXT("The campaign still starts with the authored elimination objective"), Preset.StartsInBattle() &&
        Preset.Id == GoldenLion && Preset.Objective.Goal == EMissionGoal::Eliminate &&
        Preset.Objective.TimeLimitSeconds == 360);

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

        Board.SetTerrain(Preset, ERegimentBoardTerrainContext::Battle);
        const auto CoversFort = [](TConstArrayView<FBox> Footprints, double X, double Y)
        {
            const auto At = FortressPoint({X, Y});
            return Covers(Footprints, At.X, At.Y);
        };
        const auto FortressGround = [&](FVector2D At, bool bSoilOnly = false)
        {
            return RenderedGroundHeight(*Owner, FortressPoint(At), bSoilOnly);
        };
        auto Squares = MeshFootprints(*Owner, TEXT("FortTower"));
        for (const FName Mesh : {FName(TEXT("FortTowerEnd")), FName(TEXT("FortTowerCorner")),
                FName(TEXT("FortTowerStraight")), FName(TEXT("FortTowerTee")), FName(TEXT("FortTowerCross")),
                FName(TEXT("FortTowerHigh")), FName(TEXT("FortTowerHighEnd")), FName(TEXT("FortTowerHighCorner")),
                FName(TEXT("FortTowerHighStraight")), FName(TEXT("FortTowerHighTee")), FName(TEXT("FortTowerHighCross"))})
            Squares.Append(MeshFootprints(*Owner, Mesh));
        TestEqual(TEXT("The plan has six assembled small square towers"), Squares.Num(), 6);
        for (const FVector2D At : {FVector2D(24., -5.), FVector2D(24., 5.), FVector2D(40., 13.5),
                FVector2D(51., 13.5), FVector2D(37.5, 25.5), FVector2D(39., 35.5)})
            TestTrue(FString::Printf(TEXT("An enlarged square tower stands at plan point (%.1f, %.1f)"), At.X, At.Y),
                Squares.ContainsByPredicate([&](const FBox& Bounds)
                {
                    const auto Center = Bounds.GetCenter();
                    return (FVector2D(Center.X, Center.Y) - 100. * FortressPoint(At)).Size() < 72. &&
                        FMath::IsNearlyEqual(Bounds.GetSize().X, 644.6, 17.6) &&
                        FMath::IsNearlyEqual(Bounds.GetSize().Y, 644.6, 17.6);
                }));
        TestTrue(TEXT("Umbrelstadt omits the decorative wall and tower lifts"),
            MeshFootprints(*Owner, TEXT("FortTowerLift")).IsEmpty() &&
            MeshFootprints(*Owner, TEXT("FortWallLift")).IsEmpty());
        const auto Masonry = TInlineComponentArray<UDynamicMeshComponent*>(Owner);
        const auto HasContinuousFace = [&](FVector Low, FVector High)
        {
            for (auto* Surface : Masonry)
            {
                const auto* Material = Surface->GetMaterial(0);
                if (!UsesStone(Material, TEXT("M_RegimentMireStone")))
                    continue;
                bool bFound = false;
                Surface->GetDynamicMesh()->ProcessMesh([&](const UE::Geometry::FDynamicMesh3& Mesh)
                {
                    for (int32 Face : Mesh.TriangleIndicesItr())
                    {
                        FVector A, B, C;
                        Mesh.GetTriVertices(Face, A, B, C);
                        FBox Bounds(ForceInit);
                        Bounds += A;
                        Bounds += B;
                        Bounds += C;
                        if (FMath::Abs(Bounds.Min.Y - Low.Y) <= 2. && Bounds.GetSize().Y <= 2. &&
                            Bounds.Min.X <= Low.X && Bounds.Max.X >= High.X &&
                            Bounds.Min.Z <= Low.Z && Bounds.Max.Z >= High.Z)
                        {
                            bFound = true;
                            break;
                        }
                    }
                });
                if (bFound)
                    return true;
            }
            return false;
        };
        for (const FVector Center : {FVector(28.75, 12.5, 1363.), FVector(50., 33., 1130.)})
        {
            for (double X : {-2.5, 2.5})
                for (double Y : {-2.5, 2.5})
                {
                    const auto Deck = FortressGround({Center.X + X, Center.Y + Y});
                    TestTrue(TEXT("Paving reaches all four deck quadrants at the composite tower height"),
                        Deck && FMath::IsNearlyEqual(*Deck, Center.Z * FortressScale, 2.));
                }
            const auto North = FortressPoint({Center.X, Center.Y - 5.}) * 100.;
            TestTrue(TEXT("Composite tower north face uses continuous full-width ashlar"),
                HasContinuousFace({North.X - 539., North.Y, 20.}, {North.X + 539., North.Y, Center.Z * FortressScale - 2.}));
        }
        auto Rounds = MeshFootprints(*Owner, TEXT("TowerRound"));
        Rounds.Append(MeshFootprints(*Owner, TEXT("TowerRoundHigh")));
        TestTrue(TEXT("Two round towers are on the northern skyline"),
            Rounds.Num() == 2 && CoversFort(Rounds, 40., -3.6) && CoversFort(Rounds, 51., -3.6));
        TestTrue(TEXT("The stock round silhouettes have no extra turrets"),
            MeshFootprints(*Owner, TEXT("RoofTurret")).IsEmpty());
        const auto WoodenBridge = MeshFootprints(*Owner, TEXT("BridgeSpan"));
        TestTrue(TEXT("The wooden bridge projects west from the entry along Y=0"),
            CoversFort(WoodenBridge, 13., 0.) && !CoversFort(WoodenBridge, 14., 5.));
        const auto Arches = MeshFootprints(*Owner, TEXT("FortWalkBridge"));
        const auto UpperArches = Arches.FilterByPredicate(
            [](const FBox& Bounds) { return Bounds.Min.Z > 1232. && Bounds.Min.Z < 1342.; });
        TestTrue(TEXT("Both internal arches remain above the high court"),
            UpperArches.Num() == 2 && !CoversFort(Arches, 22., 0.) && CoversFort(UpperArches, 40., 5.25) &&
            CoversFort(UpperArches, 45.5, 13.5));
        const auto Gates = TInlineComponentArray<USkeletalMeshComponent*>(Owner);
        const auto* WestGate = Gates.FindByPredicate([](const USkeletalMeshComponent* Component)
        {
            const auto* Mesh = Component->GetSkeletalMeshAsset();
            const auto At = Component->GetComponentLocation();
            return Mesh && Mesh->GetFName() == TEXT("FortGatehouse") && At.X > 1700. && At.X < 2300. &&
                FMath::Abs(At.Y) < 10. && FMath::Abs(At.Z) < 30. && Component->Bounds.BoxExtent.Z > 350.;
        });
        if (TestNotNull(TEXT("A full square gate tower stands on the eastern bridge landing"), WestGate))
        {
            auto* Pose = (*WestGate)->GetSingleNodeInstance();
            TestTrue(TEXT("The western gate is held at the end of its open pose"), Pose && Pose->GetCurrentAsset() &&
                Pose->GetCurrentAsset()->GetFName() == TEXT("GateOpen") && !Pose->IsPlaying() &&
                Pose->GetCurrentTime() >= Pose->GetLength() - .02f);
        }
        const auto* LowerGate = Gates.FindByPredicate([](const USkeletalMeshComponent* Component)
        {
            const auto* Mesh = Component->GetSkeletalMeshAsset();
            const auto At = Component->GetComponentLocation();
            const auto Expected = FortressPoint({39., 30.5}) * 100.;
            return Mesh && Mesh->GetFName() == TEXT("FortGatehouse") &&
                FVector2D(At.X, At.Y).Equals(Expected, 40.) && FMath::Abs(At.Z) < 30.;
        });
        if (TestNotNull(TEXT("The lower gatehouse stands on the enlarged gate footprint at field height"), LowerGate))
        {
            auto* Pose = (*LowerGate)->GetSingleNodeInstance();
            TestTrue(TEXT("The lower gatehouse is held open across the moat"), Pose && Pose->GetCurrentAsset() &&
                Pose->GetCurrentAsset()->GetFName() == TEXT("GateOpen") && !Pose->IsPlaying() &&
                Pose->GetCurrentTime() >= Pose->GetLength() - .02f);
        }
        for (const FVector2D At : {FVector2D(43., 1.), FVector2D(47., 6.), FVector2D(45.5, 12.)})
        {
            const auto Surface = FortressGround(At);
            TestTrue(TEXT("The paved court is 12.54 metres above the field"), Surface &&
                FMath::IsNearlyEqual(*Surface, 1254., 4.));
        }
        TestTrue(TEXT("The upper court uses the cooked stone paving material"),
            TInlineComponentArray<UDynamicMeshComponent*>(Owner).ContainsByPredicate([](const auto* Surface)
            {
                const auto* Material = Surface->GetMaterial(0);
                return UsesStone(Material, TEXT("MI_RegimentMirePaving"));
            }));
        const auto WesternTerrace = FortressGround({28., 2.5});
        TestTrue(TEXT("The western court has a separate intermediate landing"), WesternTerrace &&
            FMath::IsNearlyEqual(*WesternTerrace, 825., 20.));
        const auto AscendingBridge = FortressGround({44.5, 22.});
        TestTrue(TEXT("The stone bridge rises from the lower gate toward the high court"), AscendingBridge &&
            FMath::IsNearlyEqual(*AscendingBridge, 566.5, 14.));
        const auto CheckTread = [&](FVector2D A, FVector2D B, FVector2D C, const TCHAR* Label)
        {
            const auto First = FortressGround(A);
            const auto SameTread = FortressGround(B);
            const auto NextTread = FortressGround(C);
            TestTrue(Label, First && SameTread && NextTread && FMath::IsNearlyEqual(*First, *SameTread, 1.) &&
                FMath::IsWithinInclusive(FMath::Abs(*NextTread - *First), 19.8, 24.2));
        };
        CheckTread({30.02, 2.5}, {30.15, 2.5}, {30.35, 2.5}, TEXT("The western ascent has level treads and short stone risers"));
        CheckTread({45.5, 22.1}, {45.5, 22.2}, {45.5, 22.32}, TEXT("The rising bridge has level treads and short stone risers"));
        TestTrue(TEXT("Both west square crowns stand one tower above the gate"), WestGate &&
            Algo::CountIf(Squares, [&](const FBox& Bounds)
            {
                return Bounds.GetCenter().X < 2781. &&
                    Bounds.Max.Z > (*WestGate)->Bounds.Origin.Z + (*WestGate)->Bounds.BoxExtent.Z + 605.;
            }) == 2);
        TestTrue(TEXT("The round roofs tower above the paved court"), Algo::AllOf(Rounds,
            [](const FBox& Bounds) { const bool bWest = Bounds.GetCenter().X < 4760.;
                return FMath::IsNearlyEqual(Bounds.Max.Z, bWest ? 2579.5 : 2926., 6.); }));
        const auto Floor = FortressGround({15.7, 0.}, true);
        const auto Bank = RenderedGroundHeight(*Owner, {6., 0.});
        TestTrue(TEXT("The rendered soil drops at least four metres below the bridge"),
            Floor && Bank && *Bank - *Floor >= 400.);
        const auto River = FortressGround({14.15, 0.});
        const auto Riverbed = FortressGround({14.15, 0.}, true);
        TestTrue(TEXT("The west river lies inside the gorge below exposed banks"),
            Riverbed && Bank && River && *River > *Riverbed + 35. && *Bank - *River > 300.);
        TestTrue(TEXT("The river runs five and a half metres below the field"), River &&
            FMath::IsNearlyEqual(*River, -550., 4.));
        const FVector2D RiverCourse[] = {{15.95, -51.5}, {15.38, -9.9}, {13.67, 0.}, {15.38, 9.9},
            {21.21, 17.6}, {30.56, 21.23}, {40.73, 22.}, {48.16, 22.}, {54.21, 22.},
            {61.91, 22.39}, {68.41, 23.36}, {73.38, 24.78}, {78.5, 27.1}};
        for (const FVector2D At : RiverCourse)
        {
            const auto Water = RenderedGroundHeight(*Owner, At, false, true);
            const auto Bed = RenderedGroundHeight(*Owner, At, true);
            TestTrue(FString::Printf(TEXT("Continuous river water over a cut bed at (%.2f, %.2f)"), At.X, At.Y),
                Water && Bed && FMath::IsNearlyEqual(*Water, -550., 4.) && *Bed < *Water - 25.);
        }
        for (const FVector2D Plan : {FVector2D(38.75, 20.), FVector2D(45.3, 20.), FVector2D(51., 20.)})
        {
            const FVector2D At = FortressPoint(Plan);
            TestTrue(FString::Printf(TEXT("A low stock river arch straddles the channel at X=%.2f"), At.X),
                Arches.ContainsByPredicate([&](const FBox& Bounds)
                {
                    return FMath::IsNearlyEqual(Bounds.GetCenter().X, 100. * At.X, 35.) &&
                        Bounds.IsInsideOrOnXY(FVector(100. * At, 0.)) &&
                        FMath::IsNearlyEqual(Bounds.GetCenter().Y, 100. * At.Y, 45.) &&
                        Bounds.Min.Z < -540. && Bounds.Max.Z > 80.;
                }));
        }
        bool bHitMasonry = false;
        for (auto* Surface : Masonry)
        {
            const auto* Material = Surface->GetMaterial(0);
            if (!UsesStone(Material, TEXT("M_RegimentMireStone")))
                continue;
            Surface->GetDynamicMesh()->ProcessMesh([&](const UE::Geometry::FDynamicMesh3& Mesh)
            {
                const UE::Geometry::FDynamicMeshAABBTree3 Tree(&Mesh, true);
                double ControlDistance = 0.;
                int32 ControlFace = INDEX_NONE;
                const FVector2D Start = FortressPoint({36.3, 20.}) * 100.;
                bHitMasonry |= Tree.FindNearestHitTriangle(FRay3d(FVector(Start, 385.), FVector::ForwardVector),
                    ControlDistance, ControlFace) && ControlDistance < 330.;
                for (const double Y : {1965., 2000., 2035.})
                {
                    for (const double Z : {-500., -250.})
                    {
                        double Distance = 0.;
                        int32 Face = INDEX_NONE;
                        const FVector RayStart(Start.X, Y * FortressScale, Z * FortressScale);
                        const bool bHit = Tree.FindNearestHitTriangle(FRay3d(RayStart, FVector::ForwardVector),
                            Distance, Face);
                        TestTrue(TEXT("River passage is open through both curtains and staircase foundations"),
                            !bHit || Distance > 1914.);
                    }
                }
            });
        }
        TestTrue(TEXT("The river-passage rays probe the stone curtain below its upper wall"), bHitMasonry);
        const auto Moat = FortressGround({36., 30.5}, true);
        TestTrue(TEXT("A separate deep moat surrounds the lower gatework"), Moat && *Moat < -400.);
        const auto GateFoot = FortressGround({17.40, 2.67});
        TestTrue(TEXT("The southeast gatehouse pier is seated at the top of the rock"),
            GateFoot && *GateFoot > -20.);
        TestTrue(TEXT("The rendered gorge has a generated survey texture"),
            TInlineComponentArray<UDynamicMeshComponent*>(Owner).ContainsByPredicate([](const auto* Surface)
            {
                UTexture* Atlas = nullptr;
                const auto* Material = Surface->GetMaterial(0);
                return Material && Material->GetTextureParameterValue(FMaterialParameterInfo(TEXT("SurveyAtlas")), Atlas) &&
                    Atlas && Atlas->HasAnyFlags(RF_Transient);
            }));
        TestTrue(TEXT("Timber supports descend from the deck to the gorge floor"),
            Floor && MeshFootprints(*Owner, TEXT("BridgeSupport")).ContainsByPredicate([&](const FBox& Bounds)
            {
                return Bounds.Min.Z <= *Floor + 35. && Bounds.Max.Z > -49. && Bounds.GetSize().Z > 350.;
            }));
        auto Cliffs = MeshFootprints(*Owner, TEXT("CliffLedge"));
        Cliffs.Append(MeshFootprints(*Owner, TEXT("CliffCorner")));
        TestTrue(TEXT("Rock faces flank the wooden bridge and continue under the fort"),
            Cliffs.ContainsByPredicate([](const FBox& B) { return B.Max.Y < 0 && B.GetCenter().X < 2000.; }) &&
            Cliffs.ContainsByPredicate([](const FBox& B) { return B.Min.Y > 0 && B.GetCenter().X < 2500.; }) &&
            Cliffs.ContainsByPredicate([](const FBox& B) { return B.GetCenter().Y < -800. && B.GetCenter().X > 2500.; }));
        auto Walls = MeshFootprints(*Owner, TEXT("FortWallHigh"));
        Walls.Append(MeshFootprints(*Owner, TEXT("FortWall")));
        TestTrue(TEXT("Fitted masonry follows the angled north wall and separated perimeter runs"),
            CoversFort(Walls, 32., -4.3) && CoversFort(Walls, 45.5, -3.6) && CoversFort(Walls, 51., 5.) &&
            CoversFort(Walls, 35., 13.5) && CoversFort(Walls, 51., 22.) && CoversFort(Walls, 38.5, 19.5) &&
            CoversFort(Walls, 43., 35.5));
        TestFalse(TEXT("The obsolete rectangular perimeter is gone"),
            Covers(Walls, 27., -100.) || Covers(Walls, 27., 100.) || Covers(Walls, 201., 0.));
        TestFalse(TEXT("Masonry leaves the three courtyards open"),
            CoversFort(Walls, 33., 2.) || CoversFort(Walls, 45.5, 3.) || CoversFort(Walls, 44., 22.));

        Board.SetTerrain(Preset.Terrain, Preset.Field);
        TestTrue(TEXT("Switching to an ordinary field with the same dimensions removes the fortress"),
            MeshFootprints(*Owner, TEXT("FortWalkBridge")).IsEmpty() &&
            !TInlineComponentArray<USkeletalMeshComponent*>(Owner).ContainsByPredicate([](const auto* Component)
            {
                return Component->GetSkeletalMeshAsset() &&
                    Component->GetSkeletalMeshAsset()->GetFName() == TEXT("FortGatehouse");
            }));

        Show(TimeCup);
        TestTrue(TEXT("Switching missions removes the cliffs and gate tower"),
            MeshFootprints(*Owner, TEXT("CliffLedge")).IsEmpty() &&
            !TInlineComponentArray<USkeletalMeshComponent*>(Owner).ContainsByPredicate([](const auto* Component)
            {
                return Component->GetSkeletalMeshAsset() && Component->GetSkeletalMeshAsset()->GetFName() == TEXT("FortGatehouse");
            }));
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
        TestTrue(TEXT("Umbrelstadt keeps its northern towers at the top of the deployment map"), Preview->bPositiveYDown);
        const auto ShowsAt = [&](battle::TerrainFeature Feature, float X, float Y)
        {
            const auto At = FortressPoint({X, Y});
            return Preview->Terrain.ContainsByPredicate([&](const battle::Obstacle& Area)
            {
                return Area.feature == Feature && At.X >= Area.min_x && At.X <= Area.max_x &&
                    At.Y >= Area.min_y && At.Y <= Area.max_y;
            });
        };
        TestTrue(TEXT("The plan includes a bridge tied into the road on both banks"),
            ShowsAt(battle::TerrainFeature::Bridge, 13.f, 0.f) && ShowsAt(battle::TerrainFeature::Road, 6.f, 0.f) &&
            ShowsAt(battle::TerrainFeature::Road, 22.f, 0.f));
        TestFalse(TEXT("The road surface stops at the deck"), ShowsAt(battle::TerrainFeature::Road, 16.f, 0.f));
        TestTrue(TEXT("The deployment map marks the riverbed on both sides of the western bridge"),
            ShowsAt(battle::TerrainFeature::Barrier, 15.7f, -9.f) &&
            ShowsAt(battle::TerrainFeature::Barrier, 15.7f, 9.f) &&
            !ShowsAt(battle::TerrainFeature::Barrier, 15.7f, 0.f) &&
            ShowsAt(battle::TerrainFeature::River, 15.7f, -9.f));
        TestTrue(TEXT("The deployment map identifies the lower drawbridge separately from the moat"),
            ShowsAt(battle::TerrainFeature::Bridge, 35.f, 30.5f) &&
            !ShowsAt(battle::TerrainFeature::Barrier, 35.f, 30.5f) &&
            ShowsAt(battle::TerrainFeature::Barrier, 34.85f, 26.5f));
        for (const FVector2f At : {FVector2f(22.f, 0.f), FVector2f(40.f, 5.25f),
                FVector2f(45.5f, 13.5f), FVector2f(39.f, 30.5f)})
        {
            TestTrue(TEXT("The plan marks the bridge and all four through lanes"),
                ShowsAt(battle::TerrainFeature::Road, At.X, At.Y));
            TestFalse(TEXT("The plan leaves each of those through lanes open"),
                ShowsAt(battle::TerrainFeature::Barrier, At.X, At.Y));
        }
        TestTrue(TEXT("The plan marks tower masses and the perimeter of the three courts"),
            ShowsAt(battle::TerrainFeature::Barrier, 24.f, -5.f) && ShowsAt(battle::TerrainFeature::Barrier, 28.75f, 12.5f) &&
            ShowsAt(battle::TerrainFeature::Barrier, 50.f, 33.f) && ShowsAt(battle::TerrainFeature::Barrier, 51.f, -3.6f) &&
            ShowsAt(battle::TerrainFeature::Barrier, 45.5f, -3.6f) && ShowsAt(battle::TerrainFeature::Barrier, 51.f, 22.f));
    }

    FMissionPreset Ford;
    if (const auto Preview = LoadPlan(MissionLargeSoLeylId, Ford))
    {
        TestFalse(TEXT("The So-Leyl plan retains its map orientation"), Preview->bPositiveYDown);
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentGoldenLionDeploymentPlanTest, "RegimentBattle.Mergon.FortressDeploymentPlan", Flags)

bool FRegimentGoldenLionDeploymentPlanTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!TestTrue(TEXT("The existing battle opens in the editor"), RegimentMissionPresets::LoadBuiltIn(GoldenLion, Preset)))
        return false;
    FText Error;
    const auto Plan = BuildMissionAuthoringPreview(Preset, Error);
    if (!TestTrue(TEXT("The editor builds a tactical deployment map"), Plan && Plan->bTactical))
        return false;
    TestTrue(TEXT("Umbrelstadt keeps its northern towers at the top of the deployment map"), Plan->bPositiveYDown);
    const auto ShowsAt = [&](battle::TerrainFeature Feature, float X, float Y)
    {
        const auto At = FortressPoint({X, Y});
        return Plan->Terrain.ContainsByPredicate([&](const battle::Obstacle& Area)
        {
            return Area.feature == Feature && At.X >= Area.min_x && At.X <= Area.max_x &&
                At.Y >= Area.min_y && At.Y <= Area.max_y;
        });
    };
    TestTrue(TEXT("The plan includes a bridge tied into the road on both banks"),
        ShowsAt(battle::TerrainFeature::Bridge, 13.f, 0.f) && ShowsAt(battle::TerrainFeature::Road, 6.f, 0.f) &&
        ShowsAt(battle::TerrainFeature::Road, 22.f, 0.f));
    TestFalse(TEXT("The road surface stops at the deck"), ShowsAt(battle::TerrainFeature::Road, 16.f, 0.f));
    TestTrue(TEXT("The deployment map marks the riverbed on both sides of the western bridge"),
        ShowsAt(battle::TerrainFeature::Barrier, 15.7f, -9.f) &&
        ShowsAt(battle::TerrainFeature::Barrier, 15.7f, 9.f) &&
        !ShowsAt(battle::TerrainFeature::Barrier, 15.7f, 0.f) &&
        ShowsAt(battle::TerrainFeature::River, 15.7f, -9.f));
    TestTrue(TEXT("The deployment map identifies the lower drawbridge separately from the moat"),
        ShowsAt(battle::TerrainFeature::Bridge, 35.f, 30.5f) &&
        !ShowsAt(battle::TerrainFeature::Barrier, 35.f, 30.5f) &&
        ShowsAt(battle::TerrainFeature::Barrier, 34.85f, 26.5f));
    for (const FVector2f At : {FVector2f(22.f, 0.f), FVector2f(40.f, 5.25f),
            FVector2f(45.5f, 13.5f), FVector2f(39.f, 30.5f)})
    {
        TestTrue(TEXT("The plan marks the bridge and all four through lanes"),
            ShowsAt(battle::TerrainFeature::Road, At.X, At.Y));
        TestFalse(TEXT("The plan leaves each of those through lanes open"),
            ShowsAt(battle::TerrainFeature::Barrier, At.X, At.Y));
    }
    TestTrue(TEXT("The plan marks tower masses and the perimeter of the three courts"),
        ShowsAt(battle::TerrainFeature::Barrier, 24.f, -5.f) && ShowsAt(battle::TerrainFeature::Barrier, 28.75f, 12.5f) &&
        ShowsAt(battle::TerrainFeature::Barrier, 50.f, 33.f) && ShowsAt(battle::TerrainFeature::Barrier, 51.f, -3.6f) &&
        ShowsAt(battle::TerrainFeature::Barrier, 45.5f, -3.6f) && ShowsAt(battle::TerrainFeature::Barrier, 51.f, 22.f));
    for (int32 Team = 0; Team < 2; ++Team)
        for (int32 Slot = 0; Slot < 10; ++Slot)
            TestTrue(FString::Printf(TEXT("The editor retains team %d company %d"), Team, Slot),
                Plan->Spawns.ContainsByPredicate([&](const FMissionAuthoringSpawn& Spawn)
                {
                    return Spawn.Slot == MissionRosterIndex(Team, Slot);
                }));
    return !HasAnyErrors();
}

#endif
