#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "RegimentHillPresentation.h"
#include "RegimentFieldScenery.h"

THIRD_PARTY_INCLUDES_START
#include "battle/MarchMission.h"
#include "battle/Scenario.h"
THIRD_PARTY_INCLUDES_END

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHillPresentationTest, "RegimentBattle.Presentation.HillSurface",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHillPresentationTest::RunTest(const FString& Parameters)
{
    const battle::TerrainHill Hill;
    const auto Mesh = BuildRegimentHillMesh(Hill, 8400.0, 5300.0);
    TestTrue(TEXT("The hill and plain form one tessellated surface"), Mesh.TriangleCount() > 1000);
    const auto Bounds = Mesh.GetBounds();
    TestTrue(TEXT("Board edges are flat at the assigned width and depth"),
        FMath::IsNearlyEqual(Bounds.Max.X, 8400.0) && FMath::IsNearlyEqual(Bounds.Max.Y, 5300.0) &&
        FMath::IsNearlyZero(Bounds.Min.Z));
    TestTrue(TEXT("The summit and slope triangles face above the field"), Mesh.GetTriNormal(0).Z > 0.0);

    TSet<int32> SurfaceVertices;
    const auto* Materials = Mesh.Attributes()->GetMaterialID();
    for (const int32 TriangleId : Mesh.TriangleIndicesItr())
    {
        if (Materials->GetValue(TriangleId) != 0)
            continue;
        const auto Triangle = Mesh.GetTriangle(TriangleId);
        SurfaceVertices.Add(Triangle.A);
        SurfaceVertices.Add(Triangle.B);
        SurfaceVertices.Add(Triangle.C);
    }
    double SummitZ = 0.0;
    for (const int32 VertexId : SurfaceVertices)
    {
        const FVector3d Vertex = Mesh.GetVertex(VertexId);
        SummitZ = FMath::Max(SummitZ, Vertex.Z);
        const battle::Vec3 CorePosition{float(Vertex.X / 100), float(Vertex.Y / 100), 0};
        const FVector Foot = RegimentTerrainLocation(CorePosition, FVector(0, 0, 35), &Hill);
        if (!FMath::IsNearlyEqual(Foot.Z - 35.0, Vertex.Z, 0.02))
        {
            AddError(FString::Printf(TEXT("Vertex %d diverges from the grounded unit transform"), VertexId));
            break;
        }
    }
    TestEqual(TEXT("The mesh summit height matches BattleCore"), SummitZ, double(Hill.height_m) * 100.0);
    TestEqual(TEXT("A flat board retains the regular transform"),
        RegimentTerrainLocation({1, 2, 0}, FVector(4, 5, 6), nullptr), FVector(104, 205, 6));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentRedoubtSurfaceTest, "RegimentBattle.Presentation.RedoubtSurface",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentRedoubtSurfaceTest::RunTest(const FString&)
{
    using T = battle::TerrainFeature;
    const battle::Obstacle Areas[] = {
        {-10.f, -6.f, -4.f, 6.f, false, T::RedoubtRamp},
        {-4.f, -6.f, 8.f, -4.f, true, T::RedoubtBank},
        {-4.f, 4.f, 8.f, 6.f, true, T::RedoubtBank},
        {-4.f, -4.f, 8.f, 4.f, false, T::RedoubtInterior}
    };
    const battle::TerrainHill Hill;
    const auto Mesh = BuildRegimentHillMesh(Hill, 8400.0, 5300.0, Areas);
    bool bDitch = false, bRamp = false, bBank = false, bRearChecked = false;
    for (const int32 Id : Mesh.VertexIndicesItr())
    {
        const FVector P = Mesh.GetVertex(Id);
        const FVector Foot = RegimentTerrainLocation({float(P.X / 100), float(P.Y / 100), 0}, FVector::ZeroVector, &Hill);
        const double Relief = P.Z - Foot.Z;
        if (P.X < -400.0 && FMath::Abs(P.Y) < 400.0)
        {
            bDitch |= Relief < -20.0;
            bRamp |= Relief > 25.0;
        }
        if (P.X > -400.0 && P.X < 800.0 && FMath::Abs(P.Y) > 400.0 && FMath::Abs(P.Y) < 600.0)
            bBank |= Relief > 150.0;
        if (P.X >= 800.0 && P.X < 1000.0 && FMath::Abs(P.Y) < 400.0)
        {
            bRearChecked = true;
            if (FMath::Abs(Relief) >= .1)
                return TestTrue(TEXT("Rear opening stays flush to the gameplay surface"), false);
        }
    }
    TestTrue(TEXT("The mesh includes the rear opening"), bRearChecked);
    TestTrue(TEXT("The front ditch is cut into the ground"), bDitch);
    TestTrue(TEXT("The entry rises on the inner side of the ditch"), bRamp);
    TestTrue(TEXT("The side embankments reach the tops of their parapets"), bBank);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentRedoubtParapetTest, "RegimentBattle.Presentation.RedoubtParapet",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentRedoubtParapetTest::RunTest(const FString&)
{
    using T = battle::TerrainFeature;
    using G = ERegimentGroundMaterial;
    const battle::Obstacle Areas[] = {
        {-10.f, -14.f, -4.f, -6.f, true, T::RedoubtFrontBank},
        {-10.f, 6.f, -4.f, 14.f, true, T::RedoubtFrontBank},
        {-15.f, -14.f, -6.f, 14.f, false, T::RedoubtRamp},
        {-6.f, -14.f, 12.f, -12.f, true, T::RedoubtBank},
        {-6.f, 12.f, 12.f, 14.f, true, T::RedoubtBank},
        {-6.f, -12.f, 12.f, 12.f, false, T::RedoubtInterior}
    };
    const auto Mesh = BuildRegimentGroundMesh(nullptr, 3800.0, 2600.0, Areas);
    bool Shoulder[2] = {};
    bool bOpenRear = false, bFiringLane = false, bCutDitch = false;
    for (const auto Id : Mesh.VertexIndicesItr())
    {
        const auto V = Mesh.GetVertex(Id);
        if (V.X > -1000 && V.X < -600)
        {
            if (FMath::Abs(V.Y) < 600)
            {
                bFiringLane = true;
                TestTrue(TEXT("The central approach has only the low ramp"), V.Z <= 52.1);
            }
            else if (FMath::Abs(V.Y) > 600 && FMath::Abs(V.Y) < 1200)
                Shoulder[V.Y > 0] |= V.Z > 175.0;
        }
        if (V.X < -1000 && FMath::Abs(V.Y) < 600)
            bCutDitch |= V.Z < -30.0;
        if (V.X >= 1200.0 && FMath::Abs(V.Y) < 600)
            bOpenRear |= FMath::IsNearlyZero(V.Z);
    }
    TestTrue(TEXT("Both shot-blocking shoulders rise to the parapet crest"), Shoulder[0] && Shoulder[1]);
    TestTrue(TEXT("The trench, wide central firing lane and level rear access remain distinct"),
        bCutDitch && bFiringLane && bOpenRear);
    bool bCrownMaterial = false, bTestedInterior = false, bContinuousInterior = true;
    for (const int32 Id : Mesh.TriangleIndicesItr())
    {
        const auto Triangle = Mesh.GetTriangle(Id);
        const int32 Material = Mesh.Attributes()->GetMaterialID()->GetValue(Id);
        if (Material == int32(G::BankTurf))
            bCrownMaterial |= Mesh.GetVertex(Triangle.A).X < -600.0;
        const auto Center = (Mesh.GetVertex(Triangle.A) + Mesh.GetVertex(Triangle.B) +
            Mesh.GetVertex(Triangle.C)) / 3.0;
        if (Center.X > 0.0 && Center.X < 1000.0 && FMath::Abs(Center.Y) < 800.0)
        {
            bTestedInterior = true;
            bContinuousInterior &= Material == int32(G::Meadow);
        }
    }
    TestTrue(TEXT("The frontal crest uses the existing earthwork turf material"), bCrownMaterial);
    TestTrue(TEXT("The redoubt floor uses the surrounding ground instead of a solid rectangular fill"),
        bTestedInterior && bContinuousInterior);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentRoadSurfaceTest, "RegimentBattle.Presentation.RoadSurface",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentRoadSurfaceTest::RunTest(const FString&)
{
    const battle::Obstacle Area{-110.f, -2.1f, 110.f, 2.1f, false, battle::TerrainFeature::Road};
    const auto Mesh = BuildRegimentRoadMesh(nullptr, 11000.0, 7000.0, {&Area, 1});
    if (!TestTrue(TEXT("The road is one bounded subdivided mesh"), Mesh.TriangleCount() > 100 && Mesh.TriangleCount() < 3000))
        return false;
    const auto Bounds = Mesh.GetBounds();
    TestTrue(TEXT("Irregular shoulders fit inside the field and the road corridor"),
        Bounds.Min.X >= -11000.0 && Bounds.Max.X <= 11000.0 && Bounds.Min.Y >= -211.0 && Bounds.Max.Y <= 211.0);
    const auto* Materials = Mesh.Attributes()->GetMaterialID();
    const auto* UVs = Mesh.Attributes()->PrimaryUV();
    bool bLeft = false, bRight = false;
    double CenterZ = -1.0, RutZ = -1.0, ShoulderZ = -1.0;
    for (const int32 Id : UVs->ElementIndicesItr())
    {
        const auto UV = UVs->GetElement(Id);
        const float Across = UV.X;
        if (Across < 0.f || Across > 1.f)
            return TestTrue(TEXT("Road UV coordinates span the lane, independent of world location"), false);
        bLeft |= Across == 0.f;
        bRight |= Across == 1.f;
        if (FMath::IsNearlyZero(UV.Y))
        {
            const double Height = Mesh.GetVertex(Id).Z;
            if (FMath::IsNearlyEqual(Across, .5f))
                CenterZ = Height;
            if (FMath::IsNearlyEqual(Across, .28f))
                RutZ = Height;
            if (Across == 0.f)
                ShoulderZ = Height;
        }
    }
    TestTrue(TEXT("The material can distinguish both shoulders"), bLeft && bRight);
    TestTrue(TEXT("The road crown, recessed wheel ruts and low verges have distinct physical elevations"),
        CenterZ > RutZ + 2.0 && RutZ > ShoulderZ + 2.0 && ShoulderZ > 0.0);
    for (const int32 Id : Mesh.TriangleIndicesItr())
        if (Materials->GetValue(Id) != 0)
            return TestTrue(TEXT("The lane uses one continuous surface without parallel color strips"), false);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentWachauRoadJoinTest, "RegimentBattle.Presentation.WachauRoadJoin",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentWachauRoadJoinTest::RunTest(const FString&)
{
    const battle::MarchField Field{840, 540};
    const auto Areas = battle::MarchTerrainAreas(battle::MarchTerrain::Wachau, Field);
    const double HalfX = 100.0 * Field.HalfWidth(), HalfY = 100.0 * Field.HalfHeight();
    const auto Mesh = BuildRegimentRoadMesh(nullptr, HalfX, HalfY, Areas);
    TSet<int32> Seen;
    TArray<int32> Pending;
    for (const int32 Id : Mesh.VertexIndicesItr())
    {
        const auto Point = Mesh.GetVertex(Id);
        if (Point.Y < -HalfY + 1.0)
        {
            Seen.Add(Id);
            Pending.Add(Id);
        }
    }
    while (!Pending.IsEmpty())
    {
        const int32 Vertex = Pending.Pop(EAllowShrinking::No);
        if (Mesh.GetVertex(Vertex).Y > HalfY - 1.0)
            return true;
        for (const int32 Next : Mesh.VtxVerticesItr(Vertex))
            if (!Seen.Contains(Next))
            {
                Seen.Add(Next);
                Pending.Add(Next);
            }
    }
    return TestTrue(TEXT("The north-south ridge road stays connected through both authored joins"), false);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAlesiaEarthworksTest, "RegimentBattle.Presentation.AlesiaEarthworks",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAlesiaEarthworksTest::RunTest(const FString&)
{
    const battle::Obstacle Berm{-8.0f, -110.f, 8.0f, 110.f, true, battle::TerrainFeature::RedoubtBank};
    const auto Height = [&Berm](double Xcm, double Ycm) { return RegimentEarthworkHeightCm(Berm, Xcm, Ycm); };
    TestTrue(TEXT("The narrow Roman rampart is raised along its length"),
        Height(0.0, -7000.0) > 140.0 && Height(0.0, 0.0) > 140.0 && Height(0.0, 7000.0) > 140.0);
    TestTrue(TEXT("The rampart slopes to ground across its width"),
        Height(-780.0, 0.0) < 60.0 && Height(780.0, 0.0) < 60.0);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentRoundedWaterTest, "RegimentBattle.Presentation.RoundedWater",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentRoundedWaterTest::RunTest(const FString&)
{
    const battle::Obstacle River{-37.f, -23.f, 31.f, 18.f, false, battle::TerrainFeature::River};
    const auto Mesh = BuildRegimentGroundMesh(nullptr, 8500.0, 7600.0, {&River, 1});
    const FVector Corner(3100.0, 1800.0, 0.0);
    const auto* Materials = Mesh.Attributes()->GetMaterialID();
    double Closest = TNumericLimits<double>::Max();
    for (const int32 Id : Mesh.TriangleIndicesItr())
        if (Materials->GetValue(Id) == int32(ERegimentGroundMaterial::Water))
        {
            const auto Face = Mesh.GetTriangle(Id);
            for (const int32 Vertex : {Face.A, Face.B, Face.C})
                Closest = FMath::Min(Closest, FVector::Distance(Mesh.GetVertex(Vertex), Corner));
        }
    TestTrue(TEXT("The visible bank rounds the tactical rectangle's corner"), Closest > 70.0 && Closest < 350.0);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentNarvaEarthworksTest, "RegimentBattle.Presentation.NarvaEarthworks",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentNarvaEarthworksTest::RunTest(const FString&)
{
    constexpr auto Terrain = battle::MarchTerrain::Narva;
    constexpr battle::MarchField Field{790, 510};
    const auto Areas = battle::MarchTerrainAreas(Terrain, Field);
    const auto Mesh = BuildRegimentGroundMesh(nullptr, 100.0 * Field.HalfWidth(), 100.0 * Field.HalfHeight(),
        Areas, false, true);
    const auto Bounds = Mesh.GetBounds();
    TestTrue(TEXT("Earthwork profiles turn at the same elevation as their banks"), Bounds.Max.Z > 170.0 && Bounds.Max.Z < 225.0);
    TestTrue(TEXT("A ditch is cut into the snow plain"), Bounds.Min.Z < -30.0);

    const auto* Materials = Mesh.Attributes()->GetMaterialID();
    bool bSnowCrest = false, bEarthSlope = false;
    for (const int32 Face : Mesh.TriangleIndicesItr())
    {
        bSnowCrest |= Materials->GetValue(Face) == int32(ERegimentGroundMaterial::BankTurf);
        bEarthSlope |= Materials->GetValue(Face) == int32(ERegimentGroundMaterial::EarthBank);
    }
    TestTrue(TEXT("Both the turf crest and the outer earth slope are rendered"), bSnowCrest && bEarthSlope);

    FRegimentFieldScenery Layout;
    for (const auto& Area : Areas)
        Layout.TerrainArea(Terrain, Area, Areas, [](const FVector2D&) { return 0.0; });
    TestEqual(TEXT("The camp contains separate structures"), Layout.Instances.FindRef(TEXT("FarmPlinth")).Num(), 6);
    TestFalse(TEXT("The earthwork mesh does not have protruding corner models"), Layout.Instances.Contains(TEXT("RedoubtCorner")));
    const auto* Rails = Layout.Instances.Find(TEXT("TimberRail"));
    if (!TestTrue(TEXT("A single short timber mesh is instanced along the internal faces"),
        Rails && Rails->Num() > 30 && Rails->Num() < 140))
        return false;
    for (const auto& Rail : *Rails)
    {
        const auto Point = Rail.GetLocation() / 100.0;
        TestTrue(TEXT("Timber roots stay within a bank and away from the dry lanes"),
            std::ranges::any_of(Areas, [&](const auto& Area)
            {
                return (Area.feature == battle::TerrainFeature::RedoubtBank ||
                    Area.feature == battle::TerrainFeature::RedoubtFrontBank) &&
                    Point.X > Area.min_x && Point.X < Area.max_x && Point.Y > Area.min_y && Point.Y < Area.max_y;
            }));
    }
    TestTrue(TEXT("The decorative banks add no screening collision"), Layout.ScreenCover.empty());
    return !HasAnyErrors();
}

#endif
