#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentAncientFigures.h"
#include "RegimentEraCatalog.h"
#include "RegimentFallenPresentation.h"
#include "RegimentFigureAppearance.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "StaticMeshResources.h"
THIRD_PARTY_INCLUDES_START
#include "battle/Scenario.h"
THIRD_PARTY_INCLUDES_END

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAncientPlatformFigureTest, "RegimentBattle.Presentation.AncientPlatformFigures",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAncientPlatformFigureTest::RunTest(const FString& Parameters)
{
    using battle::BattlePlatform;
    using F = ERegimentAncientFeature;
    const auto Indian = BuildRegimentAncientPlatform(BattlePlatform::IndianElephant);
    const auto African = BuildRegimentAncientPlatform(BattlePlatform::AfricanElephant);
    for (const auto* Elephant : {&Indian, &African})
    {
        TestEqual(TEXT("One driver sits forward of the tower"), Elephant->Count(F::Driver), 1);
        TestEqual(TEXT("Two soldiers are visible in each tower"), Elephant->Count(F::TowerCrew), 2);
        TestEqual(TEXT("Elephant has ears and tusks on both sides"), Elephant->Count(F::Ear) + Elephant->Count(F::Tusk), 4);
        TestTrue(TEXT("Both soldiers have room above the elephant body"), Elephant->Bounds.Max.Z > 400.0);
        TestEqual(TEXT("One archer in each tower carries a quiver"), Elephant->Count(F::Quiver), 1);
        TestEqual(TEXT("The other tower soldier carries a visible spear"), Elephant->Count(F::CrewSpear), 1);
    }
    TestTrue(TEXT("African elephant is larger"), African.Bounds.GetSize().X > Indian.Bounds.GetSize().X + 40.0);
    TestTrue(TEXT("African ears extend the silhouette"), African.Bounds.GetSize().Y > Indian.Bounds.GetSize().Y + 25.0);

    const auto Chariot = BuildRegimentAncientPlatform(BattlePlatform::ScythedChariot);
    TestEqual(TEXT("Four horses form the team"), Chariot.Count(F::Horse), 4);
    TestEqual(TEXT("The driver has a separate pair of reins for each horse"), Chariot.Count(F::Reins), 8);
    TestEqual(TEXT("Each horse has its own breast harness"), Chariot.Count(F::BreastStrap), 4);
    TestEqual(TEXT("The chariot carries one bowman"), Chariot.Count(F::Quiver), 1);
    TestEqual(TEXT("One blade projects beyond each wheel"), Chariot.Count(F::Scythe), 2);
    TestEqual(TEXT("Driver and guard are visible"), Chariot.Count(F::Driver) + Chariot.Count(F::EngineCrew), 2);
    TestTrue(TEXT("The chariot fits within the formation cell"), Chariot.Bounds.GetSize().X <= 500.0);
    for (double Side : {-1.0, 1.0})
    {
        const FVector Aperture(-112, Side * 53, 105);
        TestFalse(TEXT("The space between the rails and posts is open"),
            Chariot.Parts.ContainsByPredicate([&](const FRegimentAncientPart& Part)
            {
                return Part.Transform.InverseTransformPosition(Aperture).GetAbsMax() <= .5;
            }));
    }

    const auto Catapult = BuildRegimentAncientPlatform(BattlePlatform::Catapult);
    const auto Ballista = BuildRegimentAncientPlatform(BattlePlatform::Ballista);
    TestEqual(TEXT("Catapult has a raised throwing arm"), Catapult.Count(F::ThrowingArm), 1);
    TestEqual(TEXT("Ballista has symmetric arms across the throwing rail"), Ballista.Count(F::BowArm), 2);
    TestEqual(TEXT("Catapult crew has two visible soldiers"), Catapult.Count(F::EngineCrew), 2);
    TestEqual(TEXT("Ballista crew has two visible soldiers"), Ballista.Count(F::EngineCrew), 2);
    TestTrue(TEXT("Catapult silhouette stands higher than the ballista"), Catapult.Bounds.Max.Z > Ballista.Bounds.Max.Z + 20.0);
    TestEqual(TEXT("The catapult has a single throwing-arm torsion bundle"), Catapult.Count(F::TorsionBundle), 1);
    TestEqual(TEXT("The ballista has a separate torsion bundle for each bow arm"), Ballista.Count(F::TorsionBundle), 2);
    TestEqual(TEXT("Each engine has a distinct winch drum"), Catapult.Count(F::Winch) + Ballista.Count(F::Winch), 2);
    for (const auto Platform : {BattlePlatform::Catapult, BattlePlatform::Ballista})
    {
        const auto Socket = RegimentAncientLaunchSocket(Platform);
        const auto& Figure = Platform == BattlePlatform::Catapult ? Catapult : Ballista;
        const auto* Projectile = Figure.Parts.FindByPredicate([](const auto& Piece) { return Piece.Feature == F::LaunchPoint; });
        if (TestNotNull(TEXT("The visible loaded projectile marks the engine launch point"), Projectile))
            TestTrue(TEXT("The projectile effect starts at the loaded projectile"),
                Socket.Equals(Projectile->Transform.GetLocation(), .01));
    }
    TestTrue(TEXT("Ordinary units use their existing models"), BuildRegimentAncientPlatform(BattlePlatform::None).Parts.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHistoricalCommandFigureTest, "RegimentBattle.Presentation.HistoricalCommandFigures",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHistoricalCommandFigureTest::RunTest(const FString&)
{
    using H = ERegimentHistoricalFigure;
    using F = ERegimentAncientFeature;
    battle::UnitSpec Rider;
    Rider.troop = battle::UnitTroop::Mounted;
    const auto Knight = RegimentHistoricalOfficerStyle(TEXT("livonian_order"), Rider, TEXT("high_medieval"), true);
    const auto Retainer = RegimentHistoricalOfficerStyle(TEXT("livonian_order"), Rider, TEXT("high_medieval"), false);
    TestTrue(TEXT("An independent Livonian commander receives order armor without requiring a roster cavalry class"),
        Knight == H::LivonianKnight);
    TestTrue(TEXT("Livonian couriers and bearers ride a lighter retainer kit"), Retainer == H::LivonianRetainer);
    TestTrue(TEXT("Both kits preserve their mounted silhouettes at proxy distance"),
        BuildRegimentHistoricalProxy(Knight).Count(F::Horse) == 1 &&
        BuildRegimentHistoricalProxy(Retainer).Count(F::Horse) == 1);
    TestTrue(TEXT("The commander's fitted mount is larger than the courier's"),
        BuildRegimentHistoricalMount(Knight).Bounds.GetSize().Z > BuildRegimentHistoricalMount(Retainer).Bounds.GetSize().Z);
    TestEqual(TEXT("A courier visibly carries a dispatch case"), BuildRegimentAdjutantKit().Count(F::DispatchSatchel), 1);
    TestTrue(TEXT("The army commander wears a broader mantle with its own clasp"),
        BuildRegimentLeaderKit(true).Bounds.GetSize().Y > BuildRegimentLeaderKit(false).Bounds.GetSize().Y);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAncientMeshBakeTest, "RegimentBattle.Presentation.AncientPlatformMeshBake",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAncientMeshBakeTest::RunTest(const FString& Parameters)
{
    using battle::BattlePlatform;
    auto* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    if (!TestNotNull(TEXT("The platform painting material is available"), Material))
        return false;
    for (const auto Platform : {BattlePlatform::IndianElephant, BattlePlatform::AfricanElephant,
        BattlePlatform::ScythedChariot, BattlePlatform::Catapult, BattlePlatform::Ballista, BattlePlatform::FieldGun})
    {
        const auto Figure = BuildRegimentAncientPlatform(Platform);
        int32 PaintSlot = INDEX_NONE;
        const auto* Mesh = MakeRegimentAncientMesh(*GetTransientPackage(), Figure, Material, PaintSlot);
        if (!TestNotNull(TEXT("The platform bakes into a transient static mesh"), Mesh))
            continue;
        TestTrue(TEXT("Faction cloth has a valid material slot"), Mesh->GetStaticMaterials().IsValidIndex(PaintSlot));
        const auto* RenderData = Mesh->GetRenderData();
        const bool bHasLod = RenderData && RenderData->LODResources.IsValidIndex(0);
        TestTrue(TEXT("The runtime mesh has a renderable LOD"), bHasLod);
        if (bHasLod)
        {
            const auto& Lod = RenderData->LODResources[0];
            TestTrue(TEXT("Faction paint is used by a nonempty render section"),
                Lod.Sections.ContainsByPredicate([PaintSlot](const FStaticMeshSection& Section)
                {
                    return Section.NumTriangles > 0 && Section.MaterialIndex == PaintSlot;
                }));
        }
        TestTrue(TEXT("The culling radius surrounds a meter-scale figure"), Mesh->GetBounds().SphereRadius > 100);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentElfSurfaceBakeTest, "RegimentBattle.Presentation.ElfSurfaceBake",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentElfSurfaceBakeTest::RunTest(const FString&)
{
    using M = ERegimentAncientMaterial;
    using P = ERegimentAncientPrimitive;
    UMaterialInterface* Basic = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    UMaterialInterface* Surface = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/Battle/Materials/M_RegimentElfSurfaces.M_RegimentElfSurfaces"));
    if (!TestNotNull(TEXT("The shared elven surface material is available"), Surface))
        return false;

    FRegimentAncientFigure Figure;
    Figure.bGenerateSimplifiedLod = true;
    Figure.bFaded = true;
    int32 PieceIndex = 0;
    for (const M Material : {M::ElfGold, M::ElfMail, M::ElfCloth, M::ElfSteel})
    {
        const FTransform Placement(FQuat::Identity, FVector(0, PieceIndex++ * 60, 0), FVector(18, 30, 40));
        Figure.Parts.Add({P::Ellipsoid, Material, Placement, ERegimentAncientFeature::None});
    }
    int32 PaintSlot = INDEX_NONE;
    const UStaticMesh* Mesh = MakeRegimentAncientMesh(*GetTransientPackage(), Figure, Basic, PaintSlot);
    if (!TestNotNull(TEXT("Textured pieces bake into a static mesh"), Mesh))
        return false;
    if (TestEqual(TEXT("Four textured surfaces share one material slot"), Mesh->GetStaticMaterials().Num(), 1))
        TestTrue(TEXT("The mesh references the cooked elven surface material"), Mesh->GetMaterial(0) == Surface);

    const auto* RenderData = Mesh->GetRenderData();
    if (!RenderData || !TestEqual(TEXT("The textured bake has a simplified LOD"), RenderData->LODResources.Num(), 2))
        return false;
    for (const FStaticMeshLODResources& Lod : RenderData->LODResources)
    {
        const auto& Buffer = Lod.VertexBuffers.StaticMeshVertexBuffer;
        // The UE fast builder pads the render buffer to MAX_STATIC_TEXCOORDS.
        if (!TestTrue(TEXT("Both LODs carry surface UV and profile data"), Buffer.GetNumTexCoords() >= 2u))
            continue;
        bool bProfiles[4] = {};
        bool bProfileMatchesPiece = true;
        bool bFaded = true;
        bool bMapped = false;
        for (uint32 Vertex = 0; Vertex < Buffer.GetNumVertices(); ++Vertex)
        {
            const FVector2f Profile = Buffer.GetVertexUV(Vertex, 1);
            const int32 Index = FMath::RoundToInt(Profile.X);
            const float Y = Lod.VertexBuffers.PositionVertexBuffer.VertexPosition(Vertex).Y;
            bProfileMatchesPiece &= Profile.X == FMath::RoundToFloat(Y / 60.f);
            if (Index >= 0 && Index < UE_ARRAY_COUNT(bProfiles))
                bProfiles[Index] = true;
            bFaded &= Profile.Y == 1.f;
            bMapped |= !Buffer.GetVertexUV(Vertex, 0).IsNearlyZero();
        }
        TestTrue(TEXT("Each LOD retains its four surface profiles"), bProfiles[0] && bProfiles[1] && bProfiles[2] && bProfiles[3]);
        TestTrue(TEXT("Every vertex keeps its piece's surface profile"), bProfileMatchesPiece);
        TestTrue(TEXT("Both LODs retain the faded palette flag"), bFaded);
        TestTrue(TEXT("Both LODs have nonzero surface UVs"), bMapped);
        TestEqual(TEXT("Both LODs batch the surfaces in one section"), Lod.Sections.Num(), 1);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentElfCrestUVTest, "RegimentBattle.Presentation.ElfCrestUV",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentElfCrestUVTest::RunTest(const FString&)
{
    FRegimentAncientFigure Crest;
    Crest.bGenerateSimplifiedLod = true;
    Crest.Parts.Add({ERegimentAncientPrimitive::ElfCrest, ERegimentAncientMaterial::ElfSteel,
        FTransform(FQuat::Identity, FVector::ZeroVector, FVector(10, 4, 30)), ERegimentAncientFeature::None});
    int32 PaintSlot = INDEX_NONE;
    const auto* Mesh = MakeRegimentAncientMesh(*GetTransientPackage(), Crest, nullptr, PaintSlot);
    if (!TestNotNull(TEXT("The swept crest bakes into a textured mesh"), Mesh) || !Mesh->GetRenderData())
        return false;

    for (const FStaticMeshLODResources& Lod : Mesh->GetRenderData()->LODResources)
    {
        const auto& Buffer = Lod.VertexBuffers.StaticMeshVertexBuffer;
        const auto& Positions = Lod.VertexBuffers.PositionVertexBuffer;
        // The procedural baker emits three vertex instances per triangle in winding order.
        float MinSideU = TNumericLimits<float>::Max();
        float MaxSideU = -TNumericLimits<float>::Max();
        bool bContinuous = true;
        for (uint32 I = 0; I + 2 < Buffer.GetNumVertices(); I += 3)
        {
            const uint32 J = I + 1;
            const uint32 K = I + 2;
            const float Z = Positions.VertexPosition(I).Z;
            if (Z == Positions.VertexPosition(J).Z && Z == Positions.VertexPosition(K).Z)
                continue;
            const FVector2f A = Buffer.GetVertexUV(I, 0);
            const FVector2f B = Buffer.GetVertexUV(J, 0);
            const FVector2f C = Buffer.GetVertexUV(K, 0);
            const float MinU = FMath::Min3(A.X, B.X, C.X);
            const float MaxU = FMath::Max3(A.X, B.X, C.X);
            MinSideU = FMath::Min(MinSideU, MinU);
            MaxSideU = FMath::Max(MaxSideU, MaxU);
            const float Determinant = (B.X - A.X) * (C.Y - A.Y) - (B.Y - A.Y) * (C.X - A.X);
            bContinuous &= Determinant > UE_SMALL_NUMBER && MaxU - MinU <= .26f;
        }
        TestTrue(TEXT("Swept side UVs preserve orientation and unwrap over the ring seam"), bContinuous);
        TestTrue(TEXT("The side chart covers a full texture repeat"), FMath::IsNearlyEqual(MaxSideU - MinSideU, 1.f, .01f));
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAncientStyleTest, "RegimentBattle.Presentation.AncientFactionStyles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAncientStyleTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("Rome uses a tall scutum"), RegimentAncientShieldStyle(TEXT("rome")) == ERegimentAncientShield::Scutum);
    TestTrue(TEXT("Persia uses a tall wicker shield"), RegimentAncientShieldStyle(TEXT("persia")) == ERegimentAncientShield::Wicker);
    TestTrue(TEXT("Gauls use an oval shield"), RegimentAncientShieldStyle(TEXT("gauls")) == ERegimentAncientShield::Oval);
    TestTrue(TEXT("Sparta uses an aspis"), RegimentAncientShieldStyle(TEXT("sparta")) == ERegimentAncientShield::Aspis);
    TestTrue(TEXT("Carthage uses its own round design"), RegimentAncientShieldStyle(TEXT("carthage")) == ERegimentAncientShield::Carthaginian);
    TestTrue(TEXT("Macedonians have a distinct pike silhouette"), RegimentAncientPikeLength(TEXT("macedon")) > 300.0);
    for (const auto Style : {ERegimentAncientShield::Scutum, ERegimentAncientShield::Carthaginian,
        ERegimentAncientShield::Aspis})
    {
        const auto Shield = BuildRegimentAncientShield(Style, true);
        TestTrue(TEXT("A modeled rear handgrip crosses the palm behind the shield face"),
            Shield.Parts.ContainsByPredicate([](const FRegimentAncientPart& Part)
            {
                return Part.Material == ERegimentAncientMaterial::Leather &&
                    Part.Transform.InverseTransformPosition(FVector(-11, 0, 0)).GetAbsMax() <= .5;
            }));
    }
    const auto Round = BuildRegimentAncientShield(ERegimentAncientShield::RoundMedieval);
    const auto ContainsPoint = [&](ERegimentAncientMaterial Material, const FVector& Point)
    {
        return Round.Parts.ContainsByPredicate([&](const auto& Piece)
        {
            return Piece.Material == Material && Piece.Transform.InverseTransformPosition(Point).GetAbsMax() <= .501;
        });
    };
    using M = ERegimentAncientMaterial;
    TestTrue(TEXT("The ordinary round shield has a center grip"), ContainsPoint(M::Leather, RegimentShieldGrip));
    for (double Side : {-1., 1.})
    {
        const FVector HandleEnd = RegimentShieldGrip + FVector(0, Side * 9, 0);
        const FVector BoardEnd(0, Side * 9, 0);
        TestTrue(TEXT("Round shield handle mounts contact the handle and the board"),
            ContainsPoint(M::Leather, HandleEnd) && ContainsPoint(M::Bronze, HandleEnd) &&
            ContainsPoint(M::Bronze, BoardEnd) && ContainsPoint(M::Wood, BoardEnd));
    }
    TestTrue(TEXT("The metal boss overlaps the painted board"),
        ContainsPoint(M::Iron, FVector(7, 0, 0)) && ContainsPoint(M::Paint, FVector(7, 0, 0)));
    TestTrue(TEXT("Ordinary spears keep their baseline length"), RegimentAncientPikeLength(TEXT("rome")) == 242.0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAdditionalEraStyleTest, "RegimentBattle.Presentation.EraFigureStyles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAdditionalEraStyleTest::RunTest(const FString&)
{
    for (int32 Index = 1; Index < int32(ERegimentEraVisual::Count); ++Index)
    {
        const auto Figure = BuildRegimentEraHeadgear(ERegimentEraVisual(Index));
        if (ERegimentEraVisual(Index) == ERegimentEraVisual::Orcish)
            TestTrue(TEXT("Orc fallback has no headgear"), Figure.Parts.IsEmpty());
        else
            TestTrue(TEXT("Other era styles have authored headgear"), Figure.Parts.Num() >= 3 && Figure.Bounds.IsValid);
    }
    TestTrue(TEXT("A giant is taller than a regular fighter"),
        RegimentEraFigureScale(ERegimentEraVisual::Giant) > RegimentEraFigureScale(ERegimentEraVisual::Classic));
    TestTrue(TEXT("A dwarf is shorter than a regular fighter"),
        RegimentEraFigureScale(ERegimentEraVisual::Dwarven) < RegimentEraFigureScale(ERegimentEraVisual::Classic));
    const auto Gun = BuildRegimentAncientPlatform(battle::BattlePlatform::FieldGun);
    TestEqual(TEXT("The field gun is an original mesh with a visible crew"),
        Gun.Count(ERegimentAncientFeature::EngineCrew), 2);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHeadgearClearanceTest, "RegimentBattle.Presentation.HeadgearFaceClearance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHeadgearClearanceTest::RunTest(const FString&)
{
    using H = ERegimentHistoricalFigure;
    using V = ERegimentEraVisual;
    const auto BlocksEye = [](const FRegimentAncientFigure& Figure, FVector Shift)
    {
        const FBox UnitBox(FVector(-.5), FVector(.5));
        for (const double Side : {-1.0, 1.0})
        {
            const FVector Eye = Shift + FVector(15.0, Side * 6.0, 150.0);
            // Keep the probe inside the helmet envelope, behind the ears of taller horses.
            const FVector Front = Eye + FVector(25.0, 0.0, 0.0);
            const FVector ThreeQuarter = Eye + FVector(25.0, Side * 11.0, 6.0);
            for (const auto& Piece : Figure.Parts)
            {
                if (Piece.Material == ERegimentAncientMaterial::Skin)
                    continue;
                const FVector Start = Piece.Transform.InverseTransformPosition(Eye);
                for (const FVector& View : {Front, ThreeQuarter})
                {
                    const FVector End = Piece.Transform.InverseTransformPosition(View);
                    if (FMath::LineBoxIntersection(UnitBox, Start, End, End - Start))
                        return true;
                }
            }
        }
        return false;
    };
    for (int32 Index = int32(H::Legionary); Index <= int32(H::LivonianRetainer); ++Index)
    {
        const auto Style = H(Index);
        const bool bVisoredHelm = Style == H::MedievalKnight || Style == H::LivonianKnight ||
            Style == H::GothicPlate || Style == H::LateKnight;
        const auto Dress = BuildRegimentHistoricalDress(Style);
        const auto Proxy = BuildRegimentHistoricalProxy(Style);
        const auto Fallen = BuildRegimentFallenBody(Style);
        const auto* Head = Proxy.Parts.FindByPredicate([](const FRegimentAncientPart& Piece)
        {
            return Piece.Material == ERegimentAncientMaterial::Skin && Piece.Transform.GetScale3D().X == 27.0 && Piece.Transform.GetScale3D().Y == 26.0;
        });
        const auto Headwear = RegimentHistoricalDressSegment(Dress, ERegimentFigureAnchor::Head);
        TestFalse(FString::Printf(TEXT("Historical headwear %d is explicitly attached to the head"), Index),
            Headwear.Parts.IsEmpty());
        if (Style == H::Legionary || Style == H::Auxiliary || Style == H::RomanCavalry)
        {
            const auto* Dome = Headwear.Parts.FindByPredicate([](const auto& Piece)
                { return Piece.Primitive == ERegimentAncientPrimitive::HelmetDome; });
            if (TestNotNull(TEXT("Roman troops wear a domed shell with a flat lower edge"), Dome))
            {
                const double RimHeight = Dome->Transform.TransformPosition(FVector(0, 0, -.5)).Z;
                TestTrue(TEXT("The shell overlaps the forehead on the near and far heads"),
                    RimHeight >= 152. && RimHeight <= 156.);
                const auto Face = BuildRegimentCostumeFace(RegimentCostumeFaceStyle(Style, V::Classic));
                TestTrue(TEXT("Every face and hair corner ends under the Roman brim"),
                    Face.Bounds.Max.Z <= RimHeight - .5);
                const double Seat = Style == H::RomanCavalry ? RegimentHistoricalSeatOffset(Style) : 0.;
                TestTrue(TEXT("The square proxy head stays below the brim at its own seat height"),
                    Head && Head->Transform.GetLocation().Z + .5 * Head->Transform.GetScale3D().Z <= RimHeight + Seat - .5);
                for (double Side : {-1., 1.})
                    TestTrue(TEXT("A cheek guard extends from the brim below the eye line"),
                        Headwear.Parts.ContainsByPredicate([&](const auto& Piece)
                        {
                            const FBox Bounds = FBox(FVector(-.5), FVector(.5)).TransformBy(Piece.Transform);
                            return Piece.Primitive == ERegimentAncientPrimitive::BeveledBlock &&
                                Bounds.IsInsideOrOn(FVector(0, Side * 15, RimHeight)) && Bounds.Min.Z < 141.;
                        }));
            }
        }
        if ((Style == H::LooseBow || Style == H::PersianArcher) && !Headwear.Parts.IsEmpty())
        {
            const auto Crown = Headwear.Parts[0].Transform.GetTranslation();
            TestTrue(TEXT("The archer cap sits forward around the head"), Crown.X > 0.);
            TestTrue(TEXT("The fitted archer crown is lower with open eyes"), Crown.Z < 168.);
        }
        if ((Style == H::Hoplite || Style == H::Sparabara) && !Headwear.Parts.IsEmpty())
            TestTrue(TEXT("The hoplite and Persian spear headpieces sit forward over the crown"),
                Headwear.Parts[0].Transform.GetLocation().X >= 1.);
        TestTrue(FString::Printf(TEXT("Historical proxy %d includes a living face only when its helmet is open"), Index),
            (Head != nullptr) == !bVisoredHelm);
        const bool bFallenHasFace = Fallen.Parts.ContainsByPredicate([](const FRegimentAncientPart& Piece)
        {
            return Piece.Material == ERegimentAncientMaterial::Hide && Piece.Transform.GetScale3D().X == 27.0 && Piece.Transform.GetScale3D().Y == 26.0 &&
                FMath::IsNearlyEqual(Piece.Transform.GetLocation().Z - .5 * Piece.Transform.GetScale3D().Z, 130.5);
        });
        TestEqual(FString::Printf(TEXT("Fallen historical style %d keeps the helmet's face policy"), Index),
            bFallenHasFace, !bVisoredHelm);
        const bool bMounted = Proxy.Count(ERegimentAncientFeature::Horse) > 0;
        const FVector Offset(bMounted ? RegimentHistoricalRiderTack(Style).Seat.X : 0.0, 0,
            bMounted ? RegimentHistoricalSeatOffset(Style) : 0.0);
        TestEqual(FString::Printf(TEXT("Historical dress %d respects the visor policy"), Index),
            BlocksEye(Dress, FVector::ZeroVector), bVisoredHelm);
        TestEqual(FString::Printf(TEXT("Historical proxy %d matches the dress eye clearance at its own height"), Index),
            BlocksEye(Proxy, Offset), bVisoredHelm);
        TestEqual(FString::Printf(TEXT("Fallen historical style %d keeps the face opening of its helmet"), Index),
            BlocksEye(RegimentHistoricalDressSegment(Fallen, ERegimentFigureAnchor::Head), FVector::ZeroVector),
            bVisoredHelm);
    }
    for (int32 Index = 1; Index < int32(V::Count); ++Index)
    {
        const auto Style = V(Index);
        const auto Hat = BuildRegimentEraHeadgear(Style);
        const FVector Shift = -RegimentEraHeadgearPose(FTransform::Identity).GetTranslation();
        TestEqual(FString::Printf(TEXT("Fallback headgear %d respects the face opening"), Index),
            BlocksEye(Hat, Shift), Style == V::Undead);
    }
    const FTransform MovingRider(FRotator(13, 155, -8), FVector(200, -130, 105), FVector(1.2));
    const FTransform HatOnRider = RegimentEraHeadgearPose(MovingRider);
    TestTrue(TEXT("An officer hat follows the same local attachment after yaw, lean, saddle height and rank scaling"),
        HatOnRider.GetRelativeTransform(MovingRider).Equals(RegimentEraHeadgearPose(FTransform::Identity), .001));
    TestTrue(TEXT("Shakos and samurai protect the head while leaving a visible face"),
        !RegimentHeadgearCoversFace(H::Fusilier, V::Shako) && !RegimentHeadgearCoversFace(H::SengokuSamurai, V::Sengoku));
    TestTrue(TEXT("Knight visors and undead skulls keep their own face silhouette"),
        RegimentHeadgearCoversFace(H::GothicPlate, V::Plate) && RegimentHeadgearCoversFace(H::None, V::Undead));
    const auto Exposed = BuildRegimentCostumeFace(ERegimentCostumeFace::Open);
    const auto Covered = BuildRegimentCostumeFace(ERegimentCostumeFace::Covered);
    TestTrue(TEXT("Only open costumes gain the visible sculpted face and both eyes"), Exposed.Parts.Num() > 10 &&
        Covered.Parts.Num() == 1 && Covered.Bounds.Max.Z < 150.0);
    TestTrue(TEXT("The animated face includes a collar overlap below the shoulders"), Exposed.Bounds.Min.Z < 112.0);
    TestTrue(TEXT("A closed helm's mail coif overlaps the shoulders and reaches inside the visor"),
        Covered.Bounds.Min.Z < 112.0 && Covered.Bounds.Max.Z > 145.0);
    for (const auto Style : {H::LivonianKnight, H::MedievalKnight, H::GothicPlate, H::LateKnight})
    {
        const auto Torso = RegimentHistoricalDressSegment(BuildRegimentHistoricalDress(Style), ERegimentFigureAnchor::Torso);
        TestTrue(FString::Printf(TEXT("Closed helmet %d leaves its sides clear of torso-anchored plates"), int32(Style)),
            Torso.Bounds.Max.Z < 140.0);
        const auto Proxy = BuildRegimentHistoricalProxy(Style);
        const auto Tack = RegimentHistoricalRiderTack(Style);
        const double Seat = RegimentHistoricalSeatOffset(Style);
        TestTrue(FString::Printf(TEXT("Closed helmet %d stays joined to the torso in the distant figure"), int32(Style)),
            Proxy.Parts.ContainsByPredicate([&](const auto& Piece)
            {
                const auto At = Piece.Transform.GetTranslation();
                const auto Half = Piece.Transform.GetScale3D() * .5;
                const bool bFootCollar = FMath::Abs(At.X) < 1.0 && At.Z - Half.Z < 112.0 &&
                    At.Z + Half.Z > 145.0;
                const bool bMountedCollar = FMath::Abs(At.X - Tack.Seat.X) < 1.0 &&
                    At.Z - Half.Z - Seat < 112.0 && At.Z + Half.Z - Seat > 145.0;
                return FMath::Abs(At.Y) < 1.0 && Half.Z > 20.0 && Half.Y < 18.0 &&
                    (bFootCollar || bMountedCollar);
            }));
    }
    const auto Fusilier = BuildRegimentHistoricalProxy(H::Fusilier);
    TestTrue(TEXT("The distant Napoleonic figure connects its chest to its head"), Fusilier.Parts.ContainsByPredicate(
        [](const auto& Part)
        {
            const auto Place = Part.Transform.GetTranslation();
            const auto Size = Part.Transform.GetScale3D();
            return FMath::Abs(Place.Y) < 1.0 && Place.Z > 115.0 && Place.Z < 128.0 &&
                Place.Z - .5 * Size.Z < 121.0 && Place.Z + .5 * Size.Z > 131.0;
        }));
    const auto LivingFallback = BuildRegimentFallenBody(H::None);
    const auto UndeadFallback = BuildRegimentFallenBody(H::None, true);
    TestEqual(TEXT("The fallen skull replaces the living face; its body retains the neck"),
        LivingFallback.Parts.Num() - UndeadFallback.Parts.Num(), Exposed.Parts.Num() - Covered.Parts.Num());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentCostumeSegmentsTest, "RegimentBattle.Presentation.CostumeSegments",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentCostumeSegmentsTest::RunTest(const FString&)
{
    using A = ERegimentFigureAnchor;
    using F = ERegimentAncientFeature;
    using H = ERegimentHistoricalFigure;
    const auto Samurai = BuildRegimentHistoricalDress(H::SengokuSamurai);
    TestTrue(TEXT("The chest stays rigid and each sode follows its own shoulder"),
        RegimentHistoricalDressSegment(Samurai, A::LeftShoulder).Count(F::Sode) == 1 &&
        RegimentHistoricalDressSegment(Samurai, A::RightShoulder).Count(F::Sode) == 1 &&
        RegimentHistoricalDressSegment(Samurai, A::Torso).Count(F::Sode) == 0);
    TestTrue(TEXT("The leg plates are mounted on both thighs"),
        !RegimentHistoricalDressSegment(Samurai, A::LeftThigh).Parts.IsEmpty() &&
        !RegimentHistoricalDressSegment(Samurai, A::RightThigh).Parts.IsEmpty());
    for (const H Rider : {H::SengokuCavalry, H::LivonianKnight, H::NapoleonicCuirassier})
    {
        const auto Standing = BuildRegimentHistoricalDress(Rider);
        const auto Mounted = BuildRegimentHistoricalProxy(Rider);
        const auto Fallen = BuildRegimentFallenBody(Rider);
        for (const A Side : {A::LeftThigh, A::RightThigh})
        {
            const auto UprightPart = RegimentHistoricalDressSegment(Standing, Side);
            const auto MountedPart = RegimentHistoricalDressSegment(Mounted, Side);
            const auto FallenPart = RegimentHistoricalDressSegment(Fallen, Side);
            const FString Label = FString::Printf(TEXT("Armored rider %d, thigh %d"), int32(Rider), int32(Side));
            if (!TestTrue(Label + TEXT(" has a leg plate in all three silhouettes"),
                !UprightPart.Parts.IsEmpty() && !MountedPart.Parts.IsEmpty() && !FallenPart.Parts.IsEmpty()))
                continue;
            TestFalse(Label + TEXT(" rotates with the distant rider's bent leg"),
                UprightPart.Parts[0].Transform.GetRotation().Equals(MountedPart.Parts[0].Transform.GetRotation(), .01));
            TestTrue(Label + TEXT(" aligns with the fallen rider's extended leg"),
                UprightPart.Parts[0].Transform.Equals(FallenPart.Parts[0].Transform, .01));
        }
    }
    TestEqual(TEXT("The adjutant kit carries one dispatch satchel"), BuildRegimentAdjutantKit().Count(F::DispatchSatchel), 1);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHistoricalFigureTest, "RegimentBattle.Presentation.HistoricalFigureProfiles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHistoricalFigureTest::RunTest(const FString&)
{
    using S = ERegimentHistoricalFigure;
    using F = ERegimentAncientFeature;
    using W = battle::RangedWeapon;
    TestTrue(TEXT("Roman infantry profiles keep different shield silhouettes"),
        RegimentHistoricalShield(S::Legionary) == ERegimentAncientShield::Scutum &&
        RegimentHistoricalShield(S::Auxiliary) == ERegimentAncientShield::Oval);
    TestTrue(TEXT("Roman cavalry carry a compact oval shield"),
        RegimentHistoricalShield(S::RomanCavalry) == ERegimentAncientShield::CavalryOval);
    TestTrue(TEXT("A Macedonian sarissa projects farther than a hoplite spear"),
        RegimentHistoricalSpearLength(S::Sarissa) > RegimentHistoricalSpearLength(S::Hoplite) + 100.0);
    TestFalse(TEXT("There is no shield on a Numidian light rider"), RegimentHistoricalShield(S::Numidian).IsSet());
    TestTrue(TEXT("Numidian tack consists of a light neck strap"),
        BuildRegimentHistoricalTack(S::Numidian).Parts.Num() == 1);
    TestTrue(TEXT("A Persian archer has a quiver and no wicker shield"),
        BuildRegimentHistoricalDress(S::PersianArcher).Count(F::Quiver) == 1 &&
        !RegimentHistoricalShield(S::PersianArcher).IsSet());
    TestTrue(TEXT("A sling has a visible pouch"), BuildRegimentLooseWeapon(W::Sling).Count(F::SlingPouch) == 1);
    TestTrue(TEXT("A javelin has a long straight shaft"), BuildRegimentLooseWeapon(W::Javelin).Bounds.GetSize().Z > 110.0);
    TestTrue(TEXT("The Old Guard bearskin stands higher than the Young Guard shako"),
        BuildRegimentHistoricalDress(S::OldGuard).Bounds.Max.Z >
        BuildRegimentHistoricalDress(S::YoungGuard).Bounds.Max.Z + 10.0);
    TestTrue(TEXT("Russian infantry have a rolled greatcoat"),
        BuildRegimentHistoricalDress(S::RussianLine).Count(F::Greatcoat) == 1);
    TestTrue(TEXT("Highlanders have an authored kilt"),
        BuildRegimentHistoricalDress(S::Highlander).Count(F::Kilt) >= 3);
    const auto HighlandProxy = BuildRegimentHistoricalProxy(S::Highlander);
    TestTrue(TEXT("The distant Highlander keeps the kilt and stands at ground level"),
        HighlandProxy.Count(F::Kilt) >= 3 && FMath::Abs(HighlandProxy.Bounds.Min.Z) < 2.0);
    const auto NumidianProxy = BuildRegimentHistoricalProxy(S::Numidian);
    TestTrue(TEXT("One horse and one rider share the distant Numidian mesh"),
        NumidianProxy.Count(F::Horse) == 1 && NumidianProxy.Bounds.Max.Z > 200.0);
    battle::UnitSpec LegacyRoman;
    TestTrue(TEXT("A legacy Roman infantry unit receives a legionary figure"),
        RegimentHistoricalStyle(S::None, TEXT("rome"), LegacyRoman, TEXT("ancient")) == S::Legionary);
    LegacyRoman.archer = true;
    LegacyRoman.ranged_weapon = W::Sling;
    TestTrue(TEXT("An actual slinger within a Roman regiment carries the loose-order figure"),
        RegimentHistoricalStyle(S::Legionary, TEXT("rome"), LegacyRoman, TEXT("ancient")) == S::LooseSling);
    TestTrue(TEXT("The stored French Young Guard profile resolves to the Young Guard figure"),
        RegimentHistoricalProfile(TEXT("young_guard")) == S::YoungGuard);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentCavalrySilhouetteTest, "RegimentBattle.Presentation.CavalrySilhouettes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentCavalrySilhouetteTest::RunTest(const FString&)
{
    using S = ERegimentHistoricalFigure;
    using F = ERegimentAncientFeature;
    using M = ERegimentAncientMaterial;
    using C = battle::CavalryClass;
    battle::UnitSpec Rider;
    Rider.troop = battle::UnitTroop::Mounted;
    const auto StyleFor = [&](const TCHAR* Faction, const TCHAR* Era, C Class)
    {
        Rider.cavalry = Class;
        return RegimentHistoricalStyle(S::None, Faction, Rider, Era);
    };
    const auto Livonian = StyleFor(TEXT("livonian_order"), TEXT("high_medieval"), C::Heavy);
    const auto LivonianLight = StyleFor(TEXT("livonian_order"), TEXT("high_medieval"), C::Light);
    const auto Cuirassier = StyleFor(TEXT("france"), TEXT("napoleonic"), C::Heavy);
    const auto Hussar = StyleFor(TEXT("france"), TEXT("napoleonic"), C::Light);
    const auto Austrian = StyleFor(TEXT("austria"), TEXT("renaissance"), C::Heavy);
    const auto AustrianLight = StyleFor(TEXT("austria"), TEXT("renaissance"), C::Light);
    const auto Saxon = StyleFor(TEXT("saxony"), TEXT("great_northern_war"), C::Heavy);
    const auto SaxonDragoon = StyleFor(TEXT("saxony"), TEXT("great_northern_war"), C::Light);
    const auto Cossack = StyleFor(TEXT("russia"), TEXT("napoleonic"), C::Light);
    const auto Numidian = StyleFor(TEXT("carthage"), TEXT("ancient"), C::Light);
    TestTrue(TEXT("Livonian heavy cavalry has its own silhouette"), Livonian != LivonianLight);
    TestTrue(TEXT("Don Cossacks are visually distinct from hussars"), Cossack != Hussar);
    TestEqual(TEXT("Light Austrian horse retains its early modern outfit"), AustrianLight, S::EarlyModernHorse);
    TestEqual(TEXT("Saxon dragoons retain their Great Northern War outfit"), SaxonDragoon, S::NorthernHorse);
    TestEqual(TEXT("Great Northern War Don Cossacks also use the light Cossack silhouette"),
        StyleFor(TEXT("russia"), TEXT("great_northern_war"), C::Light), Cossack);
    TestEqual(TEXT("Renaissance Cossack cavalry uses the light Cossack silhouette"),
        StyleFor(TEXT("cossacks"), TEXT("renaissance"), C::Light), Cossack);
    TestEqual(TEXT("Carthaginian light riders are Numidians"), Numidian, S::Numidian);

    const auto BodySize = [&](S Style)
    {
        const auto Proxy = BuildRegimentHistoricalProxy(Style);
        const auto* Body = Proxy.Parts.FindByPredicate([](const auto& Piece) { return Piece.Feature == F::Horse; });
        return Body ? Body->Transform.GetScale3D() : FVector::ZeroVector;
    };
    const FVector LivonianBody = BodySize(Livonian);
    const FVector CuirassierBody = BodySize(Cuirassier);
    const FVector CossackBody = BodySize(Cossack);
    const FVector NumidianBody = BodySize(Numidian);
    TestTrue(TEXT("Livonian horse has a substantially broader barrel than the light Cossack horse"),
        LivonianBody.Y >= CossackBody.Y + 12.0);
    TestTrue(TEXT("Cuirassier horse is longer and taller at the barrel than a hussar horse"),
        CuirassierBody.X >= BodySize(Hussar).X + 10.0 && CuirassierBody.Z > BodySize(Hussar).Z);
    TestTrue(TEXT("Austrian and Saxon cuirassiers also ride larger horses than their light counterparts"),
        BodySize(Austrian).X >= BodySize(AustrianLight).X + 10.0 &&
        BodySize(Saxon).X >= BodySize(SaxonDragoon).X + 10.0);
    TestTrue(TEXT("Numidian horse is narrower and shallower than a standard ancient horse"),
        NumidianBody.Y + 7.0 <= BodySize(S::RomanCavalry).Y && NumidianBody.Z + 6.0 <= BodySize(S::RomanCavalry).Z);
    TestTrue(TEXT("The Cossack horse keeps a lower barrel than the cuirassier horse"),
        CossackBody.Z + 8.0 <= CuirassierBody.Z);
    TestTrue(TEXT("The rider is higher over the larger horse and lower over the smallest one"),
        RegimentHistoricalSeatOffset(Livonian) > RegimentHistoricalSeatOffset(Cuirassier) &&
        RegimentHistoricalSeatOffset(Cuirassier) > RegimentHistoricalSeatOffset(Cossack) &&
        RegimentHistoricalSeatOffset(Cossack) > RegimentHistoricalSeatOffset(Numidian));

    for (const auto Style : {Livonian, Cuirassier, Austrian, Saxon, Cossack, Numidian, S::RomanCavalry})
    {
        const auto Mount = BuildRegimentHistoricalMount(Style);
        const auto Proxy = BuildRegimentHistoricalProxy(Style);
        TestTrue(TEXT("The close mount has one horse and stands at ground level"),
            Mount.Count(F::Horse) == 1 && FMath::Abs(Mount.Bounds.Min.Z) < 5.0);
        bool bAllPartsMatch = Proxy.Count(F::Horse) == 1;
        for (const auto& Part : Mount.Parts)
            bAllPartsMatch &= Proxy.Parts.ContainsByPredicate([&Part](const auto& ProxyPart)
            {
                return Part.Primitive == ProxyPart.Primitive && Part.Material == ProxyPart.Material &&
                    Part.Feature == ProxyPart.Feature && Part.Transform.Equals(ProxyPart.Transform);
            });
        TestTrue(TEXT("The distant silhouette preserves the close horse and its tack"), bAllPartsMatch);
    }

    const auto LivonianTack = BuildRegimentHistoricalTack(Livonian);
    TestTrue(TEXT("Livonian barding extends in front of the horse's shoulders"),
        LivonianTack.Bounds.Max.X > 65.0 && LivonianTack.Parts.ContainsByPredicate([](const auto& Part)
        {
            return Part.Material == M::Iron && Part.Transform.GetScale3D().Z >= 34.0;
        }));
    TestEqual(TEXT("The Numidian horse displays only a neck strap"), BuildRegimentHistoricalTack(Numidian).Parts.Num(), 1);
    const auto NapoleonicCrestHeight = BuildRegimentHistoricalDress(Cuirassier).Bounds.Max.Z;
    for (const auto Style : {Cuirassier, Austrian, Saxon})
    {
        const auto Dress = BuildRegimentHistoricalDress(Style);
        TestTrue(TEXT("A rounded iron breastplate projects from the cuirassier torso"),
            Dress.Parts.ContainsByPredicate([](const auto& Part)
            {
                return Part.Primitive == ERegimentAncientPrimitive::Ellipsoid && Part.Material == M::Iron &&
                    Part.Transform.GetLocation().X >= 15.0 &&
                    FMath::IsNearlyEqual(Part.Transform.GetLocation().Z, 110.0, 8.0) &&
                    Part.Transform.GetScale3D().Y >= 45.0;
            }));
        if (Style != Cuirassier)
            TestTrue(TEXT("Earlier headgear has a lower silhouette than the Napoleonic helmet crest"),
                Dress.Bounds.Max.Z + 5.0 < NapoleonicCrestHeight);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFigureRefreshTest, "RegimentBattle.Presentation.FigureRefresh",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFigureRefreshTest::RunTest(const FString&)
{
    using S = ERegimentHistoricalFigure;
    battle::UnitSpec Soldier;
    for (const auto* Faction : {TEXT("egypt"), TEXT("porus"), TEXT("carthage"), TEXT("gauls"),
            TEXT("scythians"), TEXT("parthians"), TEXT("sarmatians"), TEXT("diadochi")})
    {
        const auto Style = RegimentHistoricalStyle(S::None, Faction, Soldier, TEXT("ancient"));
        TestTrue(FString::Printf(TEXT("%s infantry keep a dressed silhouette in both LODs"), Faction),
            Style != S::None && BuildRegimentHistoricalDress(Style).Bounds.IsValid &&
            BuildRegimentHistoricalProxy(Style).Bounds.IsValid);
    }
    TestTrue(TEXT("The length of an auxiliary spear differs from a hoplite spear"),
        FMath::Abs(RegimentHistoricalSpearLength(S::Auxiliary) - RegimentHistoricalSpearLength(S::Hoplite)) >= 25.0);

    TMap<S, bool> CheckedFigures;
    using T = battle::UnitTroop;
    using R = ERegimentEraRole;
    const auto CheckOutfit = [&](const FRegimentEraDefinition& Era, const FRegimentEraFaction& Faction,
        R Role, const FRegimentEraTroop& Troop)
    {
        Soldier.troop = Role == R::Mounted ? T::Mounted : Role == R::Spearmen ? T::Spearman : T::Infantry;
        Soldier.archer = Role == R::Archers;
        Soldier.ranged_weapon = Troop.RangedWeapon;
        Soldier.cavalry = Troop.Cavalry;
        const auto Style = RegimentHistoricalStyle(S::None, Faction.Id, Soldier, Era.Id);
        if (!TestTrue(FString::Printf(TEXT("%s/%s has a historical figure"), *Era.Id, *Troop.Name), Style != S::None))
            return;
        if (!CheckedFigures.Contains(Style))
        {
            const auto Near = BuildRegimentHistoricalDress(Style);
            const auto Far = BuildRegimentHistoricalProxy(Style);
            TestTrue(TEXT("Each selected outfit has bounded geometry and a simplified proxy"),
                Near.Bounds.IsValid && Far.Bounds.IsValid && Far.bSimplified && Near.Parts.Num() > 3);
            CheckedFigures.Add(Style, Far.Count(ERegimentAncientFeature::Horse) == 1);
        }
        TestEqual(TEXT("Exactly one horse belongs to each mounted outfit"), CheckedFigures.FindChecked(Style),
            Role == R::Mounted);
    };
    for (const auto& Era : RegimentEraCatalog::All())
    {
        if (Era.Id == TEXT("sengoku") || Era.Id == TEXT("fantasy"))
            continue;
        for (const auto& Faction : Era.Factions)
        {
            for (const auto Role : {R::Swords, R::Spearmen, R::Archers, R::Mounted})
                CheckOutfit(Era, Faction, Role, Faction.Troops[int32(Role)]);
            for (const auto& Variant : Faction.MountVariants)
                if (Variant)
                    CheckOutfit(Era, Faction, R::Mounted, *Variant);
        }
    }

    Soldier.troop = T::Mounted;
    Soldier.cavalry = battle::CavalryClass::Heavy;
    TestEqual(TEXT("Polish heavy cavalry wear cuirassier equipment"),
        RegimentHistoricalStyle(S::None, TEXT("poland"), Soldier, TEXT("napoleonic")), S::NapoleonicCuirassier);
    Soldier.cavalry = battle::CavalryClass::Light;
    TestEqual(TEXT("Polish light cavalry keep the lancer outfit"),
        RegimentHistoricalStyle(S::None, TEXT("poland"), Soldier, TEXT("napoleonic")), S::NapoleonicLancer);

    using H = ERegimentAncientShield;
    TestTrue(TEXT("Anglo-Saxon and Rus infantry keep their configured shield shapes"),
        RegimentHistoricalShield(S::WesternMail, ERegimentEraShield::Round) == H::RoundMedieval &&
        RegimentHistoricalShield(S::EasternMail, ERegimentEraShield::Kite) == H::Kite);
    TSet<H> GreekShields;
    TSet<double> SpearLengths;
    const double Dory = RegimentHistoricalSpearLength(S::Hoplite);
    const double Sarissa = RegimentHistoricalSpearLength(S::Sarissa);
    for (uint64 Id = 1; Id <= 128; ++Id)
    {
        const double Length = RegimentAncientSpearLength(Dory, Id);
        SpearLengths.Add(Length);
        TestTrue(TEXT("All shaft variations stay within their troop silhouette"),
            Length >= Dory * .92 - .01 && Length <= Dory * 1.08 + .01 &&
            RegimentAncientSpearLength(Sarissa, Id) >= Sarissa * .96 - .01);
        TestEqual(TEXT("The same soldier keeps the same spear"), RegimentAncientSpearLength(Dory, Id), Length);
        GreekShields.Add(RegimentPaintedShieldStyle(H::Aspis, TEXT("greece"), Id));
        const auto Spartan = RegimentPaintedShieldStyle(H::Aspis, TEXT("sparta"), Id);
        TestTrue(TEXT("Spartan shields mostly share a lambda and keep plain backup faces"),
            Spartan == H::Aspis || Spartan == H::AspisLambda);
        TestEqual(TEXT("Other shield shapes keep their original identity"),
            RegimentPaintedShieldStyle(H::Scutum, TEXT("rome"), Id), H::Scutum);
    }
    TestEqual(TEXT("Four aspis paint patterns are available"), GreekShields.Num(), 4);
    TestEqual(TEXT("Five stable shaft lengths are available"), SpearLengths.Num(), 5);
    auto* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    int32 HorseSlot = INDEX_NONE;
    int32 CoatOfArmsSlot = INDEX_NONE;
    const auto* Cavalry = MakeRegimentAncientMesh(*GetTransientPackage(),
        BuildRegimentHistoricalProxy(S::NapoleonicCuirassier), Material, CoatOfArmsSlot, &HorseSlot);
    TestTrue(TEXT("The distant horse coat can be tinted independently of heraldry"),
        Cavalry && Cavalry->GetStaticMaterials().IsValidIndex(HorseSlot) && HorseSlot != CoatOfArmsSlot);
    for (const auto Style : GreekShields)
    {
        const auto Shield = BuildRegimentAncientShield(Style);
        TestTrue(TEXT("Each pattern keeps a round base and the same equipment size"),
            FMath::IsNearlyEqual(Shield.Bounds.GetSize().Y, Shield.Bounds.GetSize().Z) &&
            Shield.Bounds.GetSize().Y >= 65.0);
        int32 PaintSlot = INDEX_NONE;
        const auto* Mesh = MakeRegimentAncientMesh(*GetTransientPackage(), Shield, Material, PaintSlot);
        TestTrue(TEXT("Each painted shield bakes with a faction color slot"),
            Mesh && Mesh->GetStaticMaterials().IsValidIndex(PaintSlot));
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSengokuFigureTest, "RegimentBattle.Presentation.SengokuFigures",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSengokuFigureTest::RunTest(const FString&)
{
    using S = ERegimentHistoricalFigure;
    using F = ERegimentAncientFeature;
    using W = battle::RangedWeapon;
    using T = battle::UnitTroop;
    battle::UnitSpec Figure;
    TestEqual(TEXT("Swordsmen wear samurai armour"), RegimentSengokuStyle(Figure), S::SengokuSamurai);
    Figure.troop = T::Spearman;
    TestEqual(TEXT("Spearmen wear ashigaru equipment"), RegimentSengokuStyle(Figure), S::SengokuAshigaru);
    Figure.troop = T::Infantry;
    Figure.archer = true;
    Figure.ranged_weapon = W::Bow;
    TestEqual(TEXT("Archers use the yumi outfit"), RegimentSengokuStyle(Figure), S::SengokuArcher);
    Figure.ranged_weapon = W::Gunpowder;
    TestEqual(TEXT("Gunners use the arquebusier outfit"), RegimentSengokuStyle(Figure), S::SengokuArquebusier);
    Figure.archer = false;
    Figure.troop = T::Mounted;
    TestEqual(TEXT("Cavalry keep a separate mounted figure"), RegimentSengokuStyle(Figure), S::SengokuCavalry);

    for (const auto Style : {S::SengokuSamurai, S::SengokuAshigaru, S::SengokuArcher,
            S::SengokuArquebusier, S::SengokuCavalry})
    {
        const auto Near = BuildRegimentHistoricalDress(Style);
        const auto Far = BuildRegimentHistoricalProxy(Style);
        const bool bArmored = Style == S::SengokuSamurai || Style == S::SengokuCavalry;
        const auto Hat = bArmored ? F::Kabuto : F::Jingasa;
        TestTrue(TEXT("The period headgear remains visible in both meshes"), Near.Count(Hat) == 1 && Far.Count(Hat) == 1);
        TestTrue(TEXT("Both meshes preserve faction material"),
            Near.Parts.ContainsByPredicate([](const auto& Part) { return Part.Material == ERegimentAncientMaterial::Paint; }) &&
            Far.Parts.ContainsByPredicate([](const auto& Part) { return Part.Material == ERegimentAncientMaterial::Paint; }));
        TestEqual(TEXT("The large shoulder guards identify armour"), Near.Count(F::Sode), bArmored ? 2 : 0);
        TestTrue(TEXT("The proxy is simplified"), Far.bSimplified);
        TestEqual(TEXT("Only the cavalry proxy contains a horse"), Far.Count(F::Horse), Style == S::SengokuCavalry ? 1 : 0);
    }
    const auto Yumi = BuildRegimentSengokuWeapon(S::SengokuArcher);
    TestTrue(TEXT("The yumi has an extended upper limb above the grip"),
        Yumi.Bounds.IsValid && Yumi.Bounds.GetSize().Z >= 150.0 && Yumi.Bounds.Max.Z > -Yumi.Bounds.Min.Z * 1.6);
    TestTrue(TEXT("The arquebus has an identifiable matchlock and long horizontal silhouette"),
        BuildRegimentSengokuWeapon(S::SengokuArquebusier).Count(F::Matchlock) == 1 &&
        BuildRegimentSengokuWeapon(S::SengokuArquebusier).Bounds.GetSize().X > 100.0);
    TestTrue(TEXT("Mounted tack and a cloth field sign have individual shapes"),
        BuildRegimentHistoricalTack(S::SengokuCavalry).Parts.Num() > 3 &&
        BuildRegimentSengokuBanner(0).Count(F::Sashimono) == 1);
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSengokuBannerTest, "RegimentBattle.Presentation.SengokuBannerSilhouettes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSengokuBannerTest::RunTest(const FString&)
{
    using F = ERegimentAncientFeature;
    TSet<double> Heights, Widths, PoleTops;
    TSet<int32> Variants;
    for (uint64 Id = 6; Id <= 240; Id += 6)
    {
        const int32 Variant = RegimentSengokuBannerVariant(Id);
        TestEqual(TEXT("A wearer keeps the same flag across frames and LODs"), RegimentSengokuBannerVariant(Id), Variant);
        if (!TestTrue(TEXT("A wearer maps to an available cached banner"), Variant >= 0 && Variant < RegimentSengokuBannerVariantCount))
            continue;
        Variants.Add(Variant);
    }
    TestEqual(TEXT("Wearers in one formation get all banner shapes"), Variants.Num(), RegimentSengokuBannerVariantCount);
    for (const int32 Variant : Variants)
    {
        const auto Banner = BuildRegimentSengokuBanner(Variant);
        const auto* Cloth = Banner.Parts.FindByPredicate([](const auto& Part) { return Part.Feature == F::Sashimono; });
        if (!TestNotNull(TEXT("The back banner has an identifiable cloth panel"), Cloth))
            continue;
        const FVector Size = Cloth->Transform.GetScale3D();
        TestTrue(TEXT("The clan color remains on a narrow, readable cloth panel"),
            Cloth->Material == ERegimentAncientMaterial::Paint &&
            Size.Y >= 25.0 && Size.Y <= 40.0 && Size.Z >= 50.0 && Size.Z <= 80.0);
        TestTrue(TEXT("The L-shaped staff meets the cuirass at the same mounting point"),
            Banner.Parts.ContainsByPredicate([](const auto& Part)
            {
                return Part.Material == ERegimentAncientMaterial::Wood &&
                    Part.Transform.InverseTransformPosition(FVector(-17, 10, 94)).GetAbsMax() <= .5;
            }));
        Heights.Add(Size.Z);
        Widths.Add(Size.Y);
        PoleTops.Add(Banner.Bounds.Max.Z);
    }
    TestTrue(TEXT("Sashimono vary in cloth width, cloth height and pole height"),
        Heights.Num() >= 3 && Widths.Num() >= 3 && PoleTops.Num() >= 3);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSengokuSaddleTest, "RegimentBattle.Presentation.SengokuSaddle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSengokuSaddleTest::RunTest(const FString&)
{
    using S = ERegimentHistoricalFigure;
    using F = ERegimentAncientFeature;
    const auto Near = BuildRegimentHistoricalMount(S::SengokuCavalry);
    const auto Far = BuildRegimentHistoricalProxy(S::SengokuCavalry);
    TestEqual(TEXT("Mounted samurai use a Japanese mount with both rendering paths"), Near.Count(F::Horse), 1);
    const auto IsHorse = [](const auto& Part) { return Part.Feature == F::Horse; };
    const auto* NearHorse = Near.Parts.FindByPredicate(IsHorse);
    const auto* FarHorse = Far.Parts.FindByPredicate(IsHorse);
    if (!TestNotNull(TEXT("The near mounted samurai has a horse barrel"), NearHorse) ||
        !TestNotNull(TEXT("The far mounted samurai has a horse barrel"), FarHorse))
        return false;
    TestTrue(TEXT("Both rendering paths use the same horse silhouette"), NearHorse->Transform.Equals(FarHorse->Transform));
    const double Back = FarHorse->Transform.GetLocation().Z + FarHorse->Transform.GetScale3D().Z * .5;
    TestTrue(TEXT("The seated proxy pelvis clears the back of the horse"),
        RegimentHistoricalSeatOffset(S::SengokuCavalry) + 65.0 > Back);
    const auto IsSeat = [](const auto& Part)
    {
        return Part.Material == ERegimentAncientMaterial::Leather &&
            Part.Transform.InverseTransformPosition(FVector(0, 0, RegimentSengokuSaddleHeight - 1)).GetAbsMax() <= .5;
    };
    TestTrue(TEXT("The saddle has a surface beneath the rider in both meshes"),
        Near.Parts.ContainsByPredicate(IsSeat) && Far.Parts.ContainsByPredicate(IsSeat));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFantasyFigureTest, "RegimentBattle.Presentation.MagicalMedievalFigures",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFantasyFigureTest::RunTest(const FString& Parameters)
{
    using A = ERegimentFigureAnchor;
    using S = ERegimentHistoricalFigure;
    using P = ERegimentAncientPrimitive;
    using M = ERegimentAncientMaterial;
    const TCHAR* Prefixes[] = {TEXT("human"), TEXT("undead"), TEXT("orc"), TEXT("elf")};
    TSet<S> FactionSwordsmen;
    for (const TCHAR* Prefix : Prefixes)
    {
        const S Sword = RegimentHistoricalProfile(FString(Prefix) + TEXT("_swords"));
        const S Spear = RegimentHistoricalProfile(FString(Prefix) + TEXT("_spears"));
        const S Halberd = RegimentHistoricalProfile(FString(Prefix) + TEXT("_halberds"));
        const S Veteran = RegimentHistoricalProfile(FString(Prefix) + TEXT("_veteran_halberds"));
        FactionSwordsmen.Add(Sword);
        TestTrue(Prefix, Sword != S::None && Spear != S::None && Sword != Spear &&
            Spear != Halberd && Halberd != Veteran);
        const auto Gear = BuildRegimentHistoricalDress(Veteran);
        const auto Close = BuildRegimentFantasyWeapon(Halberd);
        const auto Far = BuildRegimentHistoricalProxy(Veteran);
        TestTrue(TEXT("A veteran's outfit follows the head and shoulder rig"), !Gear.Parts.IsEmpty() &&
            Gear.Parts.ContainsByPredicate([](const auto& Part) { return Part.Anchor == A::Head; }) &&
            Gear.Parts.ContainsByPredicate([](const auto& Part) { return Part.Anchor == A::RightShoulder; }));
        TestTrue(TEXT("Halberds have a separate steel blade missing from the plain spear"),
            Close.Parts.ContainsByPredicate([](const auto& Part)
            { return Part.Primitive == P::BeveledBlock && Part.Material == M::Iron; }) &&
            Close.Parts.Num() > BuildRegimentFantasyWeapon(Spear).Parts.Num());
        TestTrue(TEXT("The outfit remains present at distance"), Far.bSimplified && !Far.Parts.IsEmpty());
    }
    TestEqual(TEXT("Four distinct faction silhouettes"), FactionSwordsmen.Num(), 4);
    battle::UnitSpec CommanderMount{};
    CommanderMount.troop = battle::UnitTroop::Mounted;
    const auto MountedCommander = RegimentHistoricalOfficerStyle(TEXT("undead"), CommanderMount, TEXT("magical_medieval"), true);
    TestTrue(TEXT("Cursed mounted commander wears the necromancer outfit and still rides"),
        MountedCommander == S::GraveMountedNecromancer && RegimentHistoricalSeatOffset(MountedCommander) > 0. &&
        BuildRegimentFantasyWeapon(MountedCommander).Bounds.GetSize().Z > 130.);
    const auto LightHorseman = BuildRegimentHistoricalDress(S::GraveRider);
    TestTrue(TEXT("Ordinary Cursed horsemen wear linked mail over a tunic"),
        LightHorseman.Parts.ContainsByPredicate([](const auto& Piece)
        {
            return Piece.Primitive == ERegimentAncientPrimitive::Ring && Piece.Material == ERegimentAncientMaterial::Iron;
        }));
    const TPair<const TCHAR*, const TCHAR*> MountedProfiles[] = {
        {TEXT("humans"), TEXT("human_heavy_swords")},
        {TEXT("humans"), TEXT("human_veteran_heavy_swords")}, {TEXT("humans"), TEXT("human_veteran_heavy_lances")},
        {TEXT("humans"), TEXT("human_light_swords")}, {TEXT("humans"), TEXT("human_light_lances")},
        {TEXT("humans"), TEXT("human_mounted_archers")}, {TEXT("humans"), TEXT("human_mounted_crossbows")},
        {TEXT("undead"), TEXT("undead_veteran_cavalry")}, {TEXT("undead"), TEXT("undead_mounted_archers")},
        {TEXT("orcs"), TEXT("orc_veteran_cavalry")}, {TEXT("elves"), TEXT("elf_mounted_archers")}
    };
    TSet<S> MountedStyles;
    for (const auto& Entry : MountedProfiles)
    {
        battle::UnitSpec Mounted{};
        Mounted.troop = battle::UnitTroop::Mounted;
        const auto Base = RegimentHistoricalStyle(S::None, Entry.Key, Mounted, TEXT("magical_medieval"));
        const auto Specified = RegimentHistoricalProfile(Entry.Value);
        const auto Equipped = RegimentHistoricalStyle(Specified, Entry.Key, Mounted, TEXT("magical_medieval"));
        TestTrue(Entry.Value, Specified != S::None && Equipped == Specified && Equipped != Base);
        MountedStyles.Add(Equipped);
        TestTrue(TEXT("Mounted variants retain the faction mount"),
            !BuildRegimentHistoricalMount(Equipped).Parts.IsEmpty() &&
            BuildRegimentHistoricalMount(Equipped).Parts.Num() == BuildRegimentHistoricalMount(Base).Parts.Num() &&
            RegimentHistoricalRiderTack(Equipped).Seat.Equals(RegimentHistoricalRiderTack(Base).Seat));
    }
    TestEqual(TEXT("Every new mounted loadout has its own figure"), MountedStyles.Num(), int32(UE_ARRAY_COUNT(MountedProfiles)));
    for (const auto* Key : {TEXT("human_crossbows"), TEXT("undead_veteran_spears"), TEXT("undead_zombies"),
        TEXT("undead_plague_zombies"), TEXT("orc_veteran_archers"), TEXT("orc_trolls"), TEXT("elf_veteran_archers")})
    {
        const auto Profile = RegimentHistoricalProfile(Key);
        TestTrue(Key, Profile != S::None && !BuildRegimentHistoricalDress(Profile).Parts.IsEmpty());
    }
    TestTrue(TEXT("Heavy lancers use a polearm and sword cavalry uses a shorter blade"),
        RegimentFantasyMountedLance(S::CrownVeteranLanceRider) &&
        !RegimentFantasyMountedLance(S::CrownVeteranSwordRider) &&
        BuildRegimentFantasyWeapon(S::CrownVeteranLanceRider).Bounds.GetSize().Z >
            BuildRegimentFantasyWeapon(S::CrownVeteranSwordRider).Bounds.GetSize().Z);
    const auto Crossbow = BuildRegimentLooseWeapon(battle::RangedWeapon::Crossbow);
    TestTrue(TEXT("Crossbow limbs extend to both sides of the stock"),
        Crossbow.Bounds.IsValid && Crossbow.Bounds.Min.Y < -25.0 && Crossbow.Bounds.Max.Y > 25.0);
    TestTrue(TEXT("The plague zombie is broader than the ragged zombie"),
        BuildRegimentHistoricalDress(S::GravePlagueZombie).Bounds.GetSize().Y >
            BuildRegimentHistoricalDress(S::GraveZombie).Bounds.GetSize().Y);
    TestTrue(TEXT("The royal and legion mages carry staves"),
        !BuildRegimentFantasyWeapon(RegimentFantasyMageStyle(TEXT("humans"))).Parts.IsEmpty() &&
        !BuildRegimentFantasyWeapon(RegimentFantasyMageStyle(TEXT("undead"))).Parts.IsEmpty());
    TestTrue(TEXT("Unspecified orc and elf schools have no mage figure"),
        RegimentFantasyMageStyle(TEXT("elves")) == S::None &&
        RegimentFantasyMageStyle(TEXT("orcs")) == S::None);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentOrcShamanTest, "RegimentBattle.Presentation.OrcShamans",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentOrcShamanTest::RunTest(const FString&)
{
    using S = ERegimentHistoricalFigure;
    using School = battle::MagicSchool;
    using Feature = ERegimentAncientFeature;
    using Material = ERegimentAncientMaterial;
    const School Schools[] = {School::Wolf, School::Tiger, School::Aurochs};
    const S Styles[] = {S::OrcWolfShaman, S::OrcTigerShaman, S::OrcAurochsShaman};
    const Material Pelts[] = {Material::GreyWool, Material::Ochre, Material::Chestnut};
    double StaffWidths[3]{};
    for (int32 I = 0; I < UE_ARRAY_COUNT(Styles); ++I)
    {
        const S Style = RegimentFantasyMageStyle(TEXT("orcs"), Schools[I]);
        TestTrue(TEXT("Totem chooses its own foot caster"), Style == Styles[I] && RegimentFantasyMageFigure(Style)
            && !RegimentHistoricalShield(Style).IsSet());
        const auto Dress = BuildRegimentHistoricalDress(Style);
        const auto Proxy = BuildRegimentHistoricalProxy(Style);
        TestEqual(TEXT("Shaman proxy stands on foot"), Proxy.Count(Feature::Horse), 0);
        for (const auto* Figure : {&Dress, &Proxy})
        {
            TestEqual(TEXT("Orc face has both tusks"), Figure->Count(Feature::Tusk), 2);
            TestTrue(TEXT("Short tusks remain visible on the forward-set head"), Figure->Parts.ContainsByPredicate(
                [](const FRegimentAncientPart& Part) { return Part.Feature == Feature::Tusk
                    && Part.Anchor == ERegimentFigureAnchor::Head && Part.Transform.GetLocation().X > 40.
                    && Part.Transform.GetScale3D().Z < 8.; }));
            TestTrue(TEXT("Totem pelt survives proxy simplification"), Figure->Parts.ContainsByPredicate(
                [&](const FRegimentAncientPart& Part) { return Part.Material == Pelts[I]; }));
        }
        const auto Staff = BuildRegimentFantasyWeapon(Style);
        TestTrue(TEXT("Carved staff has a butt below the hand and a sign above it"),
            Staff.Bounds.IsValid && Staff.Bounds.Min.Z < -60. && Staff.Bounds.Max.Z > 100.);
        StaffWidths[I] = Staff.Bounds.GetSize().Y;
    }
    TestTrue(TEXT("Wolf ears, tiger mask and aurochs horns produce distinct staff widths"),
        StaffWidths[0] + 4. < StaffWidths[1] && StaffWidths[1] + 14. < StaffWidths[2]);
    TestTrue(TEXT("Orcs only use their own three totems"), RegimentFantasyMageStyle(TEXT("orcs"), School::Fire) == S::None);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFantasyKitTest, "RegimentBattle.Presentation.FantasyKit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFantasyKitTest::RunTest(const FString&)
{
    using S = ERegimentHistoricalFigure;
    using H = ERegimentAncientShield;
    using A = ERegimentFigureAnchor;
    using M = ERegimentAncientMaterial;
    using W = battle::RangedWeapon;

    for (const S Style : {S::OrcSword, S::OrcSpear, S::OrcHalberd, S::OrcVeteranSword,
            S::OrcVeteranHalberd, S::OrcBow, S::OrcVeteranBow, S::OrcRider, S::OrcVeteranRider, S::OrcChief})
        for (const auto& Model : {BuildRegimentHistoricalDress(Style), BuildRegimentHistoricalProxy(Style)})
            TestFalse(TEXT("Orc head is bare in both detail levels"), Model.Parts.ContainsByPredicate(
                [](const auto& Part) { return Part.Anchor == A::Head &&
                    (Part.Material == M::Bronze || Part.Material == M::Iron || Part.Material == M::Leather ||
                        (Part.Material == M::Ivory && Part.Feature != ERegimentAncientFeature::Tusk &&
                            Part.Transform.GetScale3D().Z > 3.)); }));
    const auto Span = [](const FRegimentAncientFigure& Model, M Material)
    {
        FBox Bounds(ForceInit);
        for (const auto& Part : Model.Parts)
            if (Part.Material == Material)
                Bounds += FBox(FVector(-.5), FVector(.5)).TransformBy(Part.Transform);
        return Bounds;
    };
    const auto LegionBow = BuildRegimentFantasyWeapon(S::GraveBow);
    const auto Axe = BuildRegimentFantasyWeapon(S::OrcChief);
    TestTrue(TEXT("Orc warlord has a shaft and a wide axe blade"),
        Span(Axe, M::Wood).GetSize().Z > 100. && Span(Axe, M::Iron).GetSize().Y > 50.);
    const auto SkullBounds = [](const FRegimentAncientFigure& Model)
    {
        FBox Skull(ForceInit);
        for (const auto& Part : Model.Parts)
            if (Part.Anchor == A::Head && Part.Material == M::OrcSkin &&
                Part.Primitive == ERegimentAncientPrimitive::Ellipsoid)
            {
                const FBox Bounds = FBox(FVector(-.5), FVector(.5)).TransformBy(Part.Transform);
                if (!Skull.IsValid || Bounds.Max.Z > Skull.Max.Z)
                    Skull = Bounds;
            }
        return Skull;
    };
    for (bool bProxy : {false, true})
    {
        const auto Ordinary = SkullBounds(bProxy ? BuildRegimentHistoricalProxy(S::OrcSword)
                                                : BuildRegimentHistoricalDress(S::OrcSword));
        const auto Chief = SkullBounds(bProxy ? BuildRegimentHistoricalProxy(S::OrcChief)
                                             : BuildRegimentHistoricalDress(S::OrcChief));
        const double HeadHeight = Ordinary.GetSize().Z;
        const double Difference = Chief.Max.Z * RegimentHistoricalFigureStature(S::OrcChief) -
            Ordinary.Max.Z * RegimentHistoricalFigureStature(S::OrcSword);
        TestTrue(FString::Printf(TEXT("The %s chief is taller by one ordinary orc head (%.1f cm vs %.1f cm)"),
            bProxy ? TEXT("proxy") : TEXT("rich"), Difference, HeadHeight),
            Ordinary.IsValid && Chief.IsValid && FMath::IsNearlyEqual(Difference, HeadHeight, HeadHeight * .15));
    }
    for (const S Style : {S::OrcBow, S::OrcVeteranBow})
    {
        TestTrue(TEXT("Orc archer uses its authored bow"), RegimentUsesFantasyBow(Style));
        for (const auto& Archer : {BuildRegimentHistoricalDress(Style), BuildRegimentHistoricalProxy(Style)})
        {
            const auto* Quiver = Archer.Parts.FindByPredicate([](const auto& Part)
                { return Part.Feature == ERegimentAncientFeature::Quiver; });
            TestNotNull(TEXT("Archer carries a quiver"), Quiver);
            if (Quiver)
            {
                const double MouthHeight = Quiver->Transform.TransformPosition(FVector(0, 0, .5)).Z;
                TestTrue(TEXT("Arrow fletching projects above the quiver mouth at both detail levels"),
                    Archer.Parts.ContainsByPredicate([&](const auto& Part) {
                        const FVector Center = Part.Transform.GetLocation();
                        return Part.Anchor == A::Torso && Part.Material == M::Linen &&
                            Center.X < 0 && Center.Z > MouthHeight + 4.;
                    }));
            }
        }
        const auto Bow = BuildRegimentFantasyWeapon(Style);
        for (const M Material : {M::Wood, M::Ivory, M::Linen})
        {
            const FBox OrcSpan = Span(Bow, Material);
            const FBox LegionSpan = Span(LegionBow, Material);
            TestTrue(TEXT("Orc bow limbs, nocks and string each span about 2.5 times their standard counterpart"),
                OrcSpan.IsValid && LegionSpan.IsValid &&
                FMath::IsNearlyEqual(OrcSpan.GetSize().Z, 2.5 * LegionSpan.GetSize().Z, 4.) &&
                FMath::IsNearlyZero(OrcSpan.GetCenter().Z, .1));
        }
    }
    for (const S Style : {S::OrcBow, S::OrcSword, S::OrcChief, S::GraveZombie})
        for (const auto& Model : {BuildRegimentHistoricalDress(Style), BuildRegimentHistoricalProxy(Style)})
        {
            const auto Skin = Style == S::GraveZombie ? M::ZombieSkin : M::OrcSkin;
            TestTrue(TEXT("Tintable skin exists in both the head and the limbs"),
                Model.Parts.ContainsByPredicate([&](const auto& Part) { return Part.Anchor == A::Head && Part.Material == Skin; }) &&
                Model.Parts.ContainsByPredicate([&](const auto& Part) { return Part.Anchor != A::Head && Part.Material == Skin; }));
            TestTrue(TEXT("Teeth, tusks and exposed bone have an independent tint"),
                Model.Parts.ContainsByPredicate([](const auto& Part) { return Part.Material == M::Ivory; }));
        }
    TSet<uint32> OrcTones, ZombieTones;
    for (uint64 Unit = 1; Unit <= 24; ++Unit)
    {
        OrcTones.Add(RegimentOrcSkin(Unit).ToFColor(true).ToPackedRGBA());
        ZombieTones.Add(RegimentZombieSkin(Unit).ToFColor(true).ToPackedRGBA());
    }
    TestTrue(TEXT("An ordinary regiment mixes multiple individually assigned skin tones"),
        OrcTones.Num() >= 5 && ZombieTones.Num() >= 5);
    for (const S Style : {S::GraveZombie, S::GravePlagueZombie})
        for (const auto& Model : {BuildRegimentHistoricalDress(Style), BuildRegimentHistoricalProxy(Style)})
            TestFalse(TEXT("Zombie figures have no green parts"), Model.Parts.ContainsByPredicate(
                [](const auto& Part) { return Part.Material == M::Green || Part.Material == M::OrcSkin; }));

    const auto Spear = BuildRegimentFantasyWeapon(RegimentHistoricalProfile(TEXT("human_spears")));
    const auto Crossbow = BuildRegimentLooseWeapon(W::Crossbow);
    TestTrue(TEXT("The royal spear has a long vertical shaft and the crossbow has transverse limbs"),
        Spear.Bounds.GetSize().Z > 200.0 && Crossbow.Bounds.GetSize().Y > 50.0 &&
        Crossbow.Bounds.GetSize().Z < 25.0);
    TestTrue(TEXT("Heavy royal cavalry carries a closed helmet and plated forearms"),
        RegimentHeadgearCoversFace(S::CrownRider, ERegimentEraVisual::Plate) &&
        BuildRegimentHistoricalDress(S::CrownRider).Parts.ContainsByPredicate([](const auto& Part)
        { return Part.Anchor == A::RightForearm && Part.Material == M::Iron; }));
    for (const auto Style : {S::GraveSword, S::GraveVeteranSword})
        TestTrue(TEXT("Legionaries carry rectangular shields"),
            RegimentHistoricalShield(Style, ERegimentEraShield::Rectangular) == H::Scutum);
    for (const auto* Profile : {TEXT("undead_spears"), TEXT("undead_veteran_spears")})
    {
        const auto Style = RegimentHistoricalProfile(Profile);
        const auto Shield = RegimentHistoricalShield(Style, ERegimentEraShield::Rectangular);
        const FVector ShieldSize = Shield.IsSet() ? BuildRegimentAncientShield(*Shield).Bounds.GetSize() : FVector::ZeroVector;
        TestTrue(FString::Printf(TEXT("%s carries a round shield"), Profile),
            ShieldSize.Y > 0.0 && FMath::IsNearlyEqual(ShieldSize.Y, ShieldSize.Z));
        TestTrue(FString::Printf(TEXT("%s carries a long spear"), Profile),
            BuildRegimentFantasyWeapon(Style).Bounds.GetSize().Z >= 255.0);
        const auto Dress = BuildRegimentHistoricalDress(Style);
        TestTrue(FString::Printf(TEXT("%s wears linked rings on the torso"), Profile),
            Dress.Parts.ContainsByPredicate([](const auto& Part)
            {
                return Part.Anchor == A::Torso && Part.Primitive == ERegimentAncientPrimitive::Ring &&
                    Part.Material == M::Iron;
            }));
        TestFalse(FString::Printf(TEXT("%s has no overlapping armor plates on the torso"), Profile),
            Dress.Parts.ContainsByPredicate([](const auto& Part)
            {
                const FVector Size = Part.Transform.GetScale3D();
                return Part.Anchor == A::Torso && (Part.Material == M::Iron || Part.Material == M::Bronze) &&
                    Part.Primitive == ERegimentAncientPrimitive::BeveledBlock && Size.Y > 30.0;
            }));
    }
    TestTrue(TEXT("Elven sword infantry carries a pointed leaf shield"),
        RegimentHistoricalShield(S::ElfSword, ERegimentEraShield::Kite) == H::ElvenLeaf);
    for (const auto Style : {S::ElfBow, S::ElfVeteranBow})
    {
        const auto Archer = BuildRegimentHistoricalDress(Style);
        TestFalse(TEXT("The elven foot archer has hair and exposed ears without metal headgear"),
            Archer.Parts.ContainsByPredicate([](const auto& Part)
            { return Part.Anchor == A::Head && (Part.Material == M::Bronze || Part.Material == M::Iron); }));
        const auto Bow = BuildRegimentFantasyWeapon(Style);
        TestTrue(TEXT("The elven bow has long narrow upright limbs"),
            Bow.Bounds.GetSize().Z > 125.0 && Bow.Bounds.GetSize().Y < 10.0);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentGraveVariationTest, "RegimentBattle.Presentation.GraveVariation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentGraveVariationTest::RunTest(const FString&)
{
    using S = ERegimentHistoricalFigure;
    using M = ERegimentAncientMaterial;
    using A = ERegimentFigureAnchor;
    using P = ERegimentAncientPrimitive;
    const auto CheckDress = [this](const FRegimentAncientFigure& Archer, const FRegimentAncientFigure& Swordsman)
    {
        TestTrue(TEXT("Archer's armor reads as light mail"), Archer.Parts.ContainsByPredicate([](const auto& Part)
        {
            return Part.Anchor == A::Torso && Part.Material == M::GreyWool &&
                Part.Transform.GetLocation().Z > 100. && Part.Transform.GetScale3D().Z > 30.;
        }));
        const auto ChestWidth = [](const FRegimentAncientFigure& Model)
        {
            double Width = 0.;
            for (const auto& Part : Model.Parts)
                if (Part.Anchor == A::Torso && FMath::Abs(Part.Transform.GetLocation().Y) < 1. &&
                    Part.Transform.GetLocation().Z >= 82. && Part.Transform.GetLocation().Z <= 119.)
                    Width = FMath::Max(Width, Part.Transform.GetScale3D().Y);
            return Width;
        };
        TestTrue(TEXT("Archer is slimmer than a legionary"), ChestWidth(Archer) < ChestWidth(Swordsman));
        TestFalse(TEXT("Archer helmet has no crest"), Archer.Parts.ContainsByPredicate([](const auto& Part)
        {
            return Part.Anchor == A::Head && Part.Material == M::Scarlet;
        }));
    };
    CheckDress(BuildRegimentHistoricalDress(S::GraveBow), BuildRegimentHistoricalDress(S::GraveSword));
    CheckDress(BuildRegimentHistoricalProxy(S::GraveBow), BuildRegimentHistoricalProxy(S::GraveSword));
    for (const auto& Legionary : {BuildRegimentHistoricalDress(S::GraveSword), BuildRegimentHistoricalProxy(S::GraveSword)})
    {
        double JawFront = 0.;
        double MouthFront = 0.;
        for (const auto& Part : Legionary.Parts)
        {
            if (Part.Anchor != A::Head || Part.Transform.GetLocation().Z < 130. || Part.Transform.GetLocation().Z > 142.)
                continue;
            const double Front = FBox(FVector(-.5), FVector(.5)).TransformBy(Part.Transform).Max.X;
            if (Part.Material == M::Ivory)
                JawFront = FMath::Max(JawFront, Front);
            if (Part.Material == M::Dark)
                MouthFront = FMath::Max(MouthFront, Front);
        }
        TestTrue(TEXT("The mouth breaks the front plane of the skull"), MouthFront > JawFront + .5);
    }

    TArray<double> BladePlanes;
    for (const auto& Part : BuildRegimentFantasyWeapon(S::GraveMage).Parts)
        if (Part.Primitive == P::BeveledBlock && Part.Transform.GetLocation().Z > 100.)
            BladePlanes.Add(FBox(FVector(-.5), FVector(.5)).TransformBy(Part.Transform).Max.X);
    TestTrue(TEXT("The crescent's overlapping edge and spine have separate surface planes"),
        BladePlanes.Num() == 2 && FMath::Abs(BladePlanes[0] - BladePlanes[1]) > .5);

    TSet<S> ZombieStyles;
    TSet<S> PlagueStyles;
    TSet<S> Mages;
    for (uint64 Id = 1; Id <= 96; ++Id)
    {
        ZombieStyles.Add(RegimentZombieStyle(S::GraveZombie, Id));
        PlagueStyles.Add(RegimentZombieStyle(S::GravePlagueZombie, Id));
        Mages.Add(RegimentGraveMageStyle(Id));
    }
    for (const auto* Styles : {&ZombieStyles, &PlagueStyles})
    {
        TestEqual(TEXT("Each zombie troop has standing, crawling and three equipped silhouettes"), Styles->Num(), 5);
        int32 Armed = 0;
        for (const auto Style : *Styles)
        {
            const auto Dress = BuildRegimentHistoricalDress(Style);
            const auto Proxy = BuildRegimentHistoricalProxy(Style);
            TestTrue(TEXT("Zombie variants retain their skin slot"), RegimentZombieFigure(Style) &&
                Dress.Parts.ContainsByPredicate([](const auto& Part) { return Part.Material == M::ZombieSkin; }) &&
                Proxy.Parts.ContainsByPredicate([](const auto& Part) { return Part.Material == M::ZombieSkin; }));
            if (RegimentCrawlingZombie(Style))
                TestTrue(TEXT("Crawler is low and reaches forward at both levels"), Dress.Bounds.Max.Z < 90. &&
                    Proxy.Bounds.Max.Z < 90. && Dress.Bounds.GetSize().X > 120. && Proxy.Bounds.GetSize().X > 120.);
            if (!BuildRegimentFantasyWeapon(Style).Parts.IsEmpty())
                ++Armed;
        }
        TestEqual(TEXT("Three standing styles carry authored props"), Armed, 3);
    }
    TestTrue(TEXT("Both mage silhouettes appear"), Mages.Contains(S::GraveMage) && Mages.Contains(S::GraveMageUncloaked));
    TestTrue(TEXT("Cloakless grave mage keeps her staff and has a shorter rear silhouette"),
        RegimentFantasyMageFigure(S::GraveMageUncloaked) &&
        !BuildRegimentFantasyWeapon(S::GraveMageUncloaked).Parts.IsEmpty() &&
        BuildRegimentHistoricalDress(S::GraveMageUncloaked).Bounds.Min.X >
            BuildRegimentHistoricalDress(S::GraveMage).Bounds.Min.X + 4.);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentOrcSilhouetteTest, "RegimentBattle.Presentation.OrcSilhouette",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentOrcSilhouetteTest::RunTest(const FString& Parameters)
{
    using A = ERegimentFigureAnchor;
    using F = ERegimentAncientFeature;
    using S = ERegimentHistoricalFigure;
    using M = ERegimentAncientMaterial;
    const auto HasFace = [](const FRegimentAncientFigure& Model)
    {
        const auto* Cranium = Model.Parts.FindByPredicate([](const auto& Part)
        {
            const FVector Size = Part.Transform.GetScale3D();
            return Part.Anchor == A::Head && Part.Material == M::OrcSkin &&
                FMath::IsWithinInclusive(Size.Z, 27.0, 33.0) && FMath::IsWithinInclusive(Size.Y, 29.0, 35.0);
        });
        if (!Cranium || Model.Count(F::Tusk) != 2)
            return false;
        const double CraniumFront = Cranium->Transform.GetLocation().X + .5 * Cranium->Transform.GetScale3D().X;
        return !Model.Parts.ContainsByPredicate([&](const auto& Part)
        {
            return Part.Feature == F::Tusk &&
                (Part.Transform.GetScale3D().Z >= 8.0 || Part.Transform.GetLocation().X > CraniumFront + 4.0);
        });
    };
    TestTrue(TEXT("A complete orc head replaces the standard human face"),
        RegimentHeadgearCoversFace(S::OrcSword, ERegimentEraVisual::Orcish) &&
        HasFace(BuildRegimentHistoricalDress(S::OrcSword)));
    TestTrue(TEXT("The distant orc retains the smaller head silhouette"), HasFace(BuildRegimentHistoricalProxy(S::OrcSword)));
    for (const auto& Troll : {BuildRegimentHistoricalDress(S::OrcTroll), BuildRegimentHistoricalProxy(S::OrcTroll)})
    {
        TestTrue(TEXT("The troll has its own broad chest and compact head"),
            Troll.Count(F::Tusk) == 2 && Troll.Parts.ContainsByPredicate([](const auto& Part)
            {
                return Part.Anchor == A::Torso && Part.Material == M::Green && Part.Transform.GetScale3D().Y >= 80.0;
            }));
    }
    const double TrollScale = RegimentEraFigureScale(ERegimentEraVisual::Orcish) *
        RegimentHistoricalFigureStature(S::OrcTroll);
    for (const auto& Troll : {BuildRegimentHistoricalDress(S::OrcTroll), BuildRegimentHistoricalProxy(S::OrcTroll)})
    {
        const FBox Head = RegimentHistoricalDressSegment(Troll, A::Head).Bounds;
        const double HeightInHumanStatures = Head.Max.Z * TrollScale / RegimentFigureReferenceHeight;
        TestTrue(FString::Printf(TEXT("The troll's skull reaches about 2.5 standing humans (actual %.2f)"),
            HeightInHumanStatures), Head.IsValid && FMath::IsNearlyEqual(HeightInHumanStatures, 2.5, .025));
    }
    const auto Club = BuildRegimentFantasyWeapon(S::OrcTroll);
    TestTrue(TEXT("The troll's wooden club extends from its grip to the head"),
        Club.Bounds.IsValid && Club.Bounds.Min.Z < -12.0 && Club.Bounds.Max.Z > 100.0 &&
        Club.Parts.ContainsByPredicate([](const auto& Part) { return Part.Material == M::Wood; }));
    TestTrue(TEXT("The orc body uses the same 30 percent scale increase as its equipment"),
        FMath::IsNearlyEqual(RegimentEraFigureScale(ERegimentEraVisual::Orcish), 1.30));
    for (const auto& Model : {BuildRegimentHistoricalDress(S::OrcSword), BuildRegimentHistoricalProxy(S::OrcSword)})
    {
        TestTrue(TEXT("Both ears sit ahead of the chest center"),
            Model.Count(F::Ear) == 2 && !Model.Parts.ContainsByPredicate([](const auto& Part)
            {
                return Part.Feature == F::Ear && Part.Transform.GetLocation().X < 21.0;
            }));
        TestTrue(TEXT("The broad neck meets the jaw and the torso"),
            Model.Parts.ContainsByPredicate([](const auto& Part)
            {
                return Part.Anchor == A::Head && Part.Material == M::OrcSkin &&
                    Part.Transform.GetLocation().Z < 133.0 && Part.Transform.GetScale3D().Z >= 26.0;
            }));
        TestFalse(TEXT("The orc head carries no upright human coif"),
            Model.Parts.ContainsByPredicate([](const auto& Part) { return Part.Material == M::GreyWool; }));
    }
    const auto IsBronzeShell = [](const auto& Part)
    {
        return Part.Anchor == A::Torso && Part.Material == M::Bronze && Part.Transform.GetScale3D().Y >= 49;
    };
    TestTrue(TEXT("The veteran's broad bronze shell distinguishes it from the leather-clad swordsman"),
        BuildRegimentHistoricalDress(S::OrcVeteranSword).Parts.ContainsByPredicate(IsBronzeShell) &&
        !BuildRegimentHistoricalDress(S::OrcSword).Parts.ContainsByPredicate(IsBronzeShell));
    return !HasAnyErrors();
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentRoyalMageDressTest, "RegimentBattle.Fantasy.RoyalMageDress",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentRoyalMageDressTest::RunTest(const FString&)
{
    using School = battle::MagicSchool;
    using A = ERegimentFigureAnchor;
    using M = ERegimentAncientMaterial;
    const School Schools[] = {School::Fire, School::Nature, School::Air, School::Water, School::Illusion};
    TSet<ERegimentHistoricalFigure> Styles;
    TSet<M> Cloth;
    for (School Current : Schools)
    {
        const auto Style = RegimentFantasyMageStyle(TEXT("humans"), Current);
        Styles.Add(Style);
        TestTrue(TEXT("School dress is recognized as a staff caster"), RegimentFantasyMageFigure(Style));
        TestFalse(TEXT("School caster keeps a staff"), BuildRegimentFantasyWeapon(Style).Parts.IsEmpty());
        const auto Model = BuildRegimentHistoricalDress(Style);
        bool bCone = false;
        for (const auto& Part : Model.Parts)
        {
            if (Part.Anchor == A::Head)
            {
                TestTrue(TEXT("Headgear remains centered"), FMath::IsNearlyZero(Part.Transform.GetLocation().Y));
                if (Part.Primitive == ERegimentAncientPrimitive::Taper)
                {
                    bCone = true;
                    Cloth.Add(Part.Material);
                }
            }
            if (Part.Anchor == A::LeftShoulder || Part.Anchor == A::RightShoulder)
                TestTrue(TEXT("Shoulders have no gray armor"), Part.Material != M::GreyWool && Part.Material != M::Iron);
        }
        TestTrue(TEXT("School caster wears readable headgear"), bCone);
    }
    TestEqual(TEXT("Each royal school has its own style"), Styles.Num(), 5);
    TestEqual(TEXT("Each royal school has its own hat cloth"), Cloth.Num(), 5);
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentElvenKitTest, "RegimentBattle.Presentation.ElvenKit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentElvenKitTest::RunTest(const FString&)
{
    using S = ERegimentHistoricalFigure;
    using P = ERegimentAncientPrimitive;
    using M = ERegimentAncientMaterial;
    using H = ERegimentAncientShield;
    constexpr auto Faction = TEXT("elves");
    constexpr auto Era = TEXT("magical_medieval");
    battle::UnitSpec Soldier;
    const S SwordProfile = RegimentHistoricalProfile(TEXT("elf_swords"));
    int32 MailCount = 0;
    bool bStable = true;
    bool bOrdinarySword = true;
    for (uint64 Id = 1; Id <= 96; ++Id)
    {
        Soldier.id = {Id};
        const auto Dress = RegimentHistoricalStyle(SwordProfile, Faction, Soldier, Era);
        MailCount += Dress == S::ElfSwordMail;
        bStable &= Dress == RegimentHistoricalStyle(SwordProfile, Faction, Soldier, Era);
        bOrdinarySword &= Dress == S::ElfSword || Dress == S::ElfSwordMail;
    }
    TestTrue(TEXT("Ordinary swordsmen get a stable mix of plated and mail outfits"),
        bStable && bOrdinarySword && MailCount > 0 && MailCount < 48);
    TestTrue(TEXT("Elf sword costume selection leaves the veteran profile intact"),
        RegimentHistoricalStyle(S::ElfVeteranSword, Faction, Soldier, Era) == S::ElfVeteranSword);
    TestTrue(TEXT("A foot elf officer wears the warden outfit"),
        RegimentHistoricalOfficerStyle(Faction, Soldier, Era, true) == S::ElfWarden);
    TestTrue(TEXT("A foot elf musician uses the plated sword outfit"),
        RegimentHistoricalOfficerStyle(Faction, Soldier, Era, false) == S::ElfSword);
    Soldier.troop = battle::UnitTroop::Mounted;
    const auto Mounted = RegimentHistoricalOfficerStyle(Faction, Soldier, Era, true);
    TestTrue(TEXT("A mounted elf officer keeps the rider and its mount"),
        Mounted == S::ElfRider && BuildRegimentHistoricalProxy(Mounted).Count(ERegimentAncientFeature::Horse) == 1);
    TestFalse(TEXT("Elven spearmen carry no battlefield shield"),
        RegimentHistoricalShield(S::ElfSpear, ERegimentEraShield::Kite).IsSet());
    for (const S Dress : {S::ElfSword, S::ElfSwordMail, S::ElfVeteranSword})
    {
        TestTrue(TEXT("Every elven sword outfit selects the leaf shield"),
            RegimentHistoricalShield(Dress, ERegimentEraShield::Kite) == H::ElvenLeaf);
    }
    for (const S Dress : {S::ElfSword, S::ElfSwordMail, S::ElfVeteranSword, S::ElfWarden})
    {
        const auto Sword = BuildRegimentFantasyWeapon(Dress);
        TestTrue(TEXT("The elven sword has a slim silver blade and a gold hilt"),
            Sword.Parts.ContainsByPredicate([](const auto& Piece)
            {
                const FVector Size = Piece.Transform.GetScale3D();
                return Piece.Material == M::ElfSteel && Size.Y <= 6.0 && Size.Z >= 65.0;
            }) &&
            Sword.Parts.ContainsByPredicate([](const auto& Piece) { return Piece.Material == M::ElfGold; }));
    }
    const auto Spear = BuildRegimentFantasyWeapon(S::ElfSpear);
    TestTrue(TEXT("Elf spearmen have a full-length weapon with an authored steel point"),
        Spear.Bounds.GetSize().Z > 210.0 &&
        Spear.Parts.ContainsByPredicate([](const auto& Piece) { return Piece.Material == M::ElfSteel; }));
    const auto Shield = BuildRegimentAncientShield(H::ElvenLeaf);
    const FVector Size = Shield.Bounds.GetSize();
    TestTrue(TEXT("A continuous elongated gold shell is the largest shield part"),
        Shield.Parts.ContainsByPredicate([Size](const auto& Piece)
        {
            return Piece.Primitive == P::ElfLeafShield && Piece.Material == M::ElfGold &&
                Piece.Transform.GetScale3D().Z == Size.Z && Size.Z > 2.0 * Size.Y;
        }));
    int32 PaintSlot = INDEX_NONE;
    const auto* Mesh = MakeRegimentAncientMesh(*GetTransientPackage(), Shield, nullptr, PaintSlot);
    TestTrue(TEXT("Leaf shield builds with no team-paint overlay"), Mesh && PaintSlot == INDEX_NONE);
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentBansrotKitTest, "RegimentBattle.Presentation.BansrotKit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentBansrotKitTest::RunTest(const FString&)
{
    using S = ERegimentHistoricalFigure;
    using F = ERegimentAncientFeature;
    using A = ERegimentFigureAnchor;
    constexpr auto Era = TEXT("magical_medieval");
    constexpr auto Faction = TEXT("bansrot");
    battle::UnitSpec Soldier;
    TestTrue(TEXT("A Bansrot officer uses the demon sword outfit"),
        RegimentHistoricalOfficerStyle(Faction, Soldier, Era, true) == S::BansrotSword);
    TestTrue(TEXT("A Bansrot recruit defaults to the demon sword outfit"),
        RegimentHistoricalStyle(S::None, Faction, Soldier, Era) == S::BansrotSword);
    TestTrue(TEXT("Sword roster style resolves to its Bansrot outfit"),
        RegimentHistoricalProfile(TEXT("bansrot_sword")) == S::BansrotSword);
    TestTrue(TEXT("Chain roster style resolves to its Bansrot outfit"),
        RegimentHistoricalProfile(TEXT("bansrot_chain")) == S::BansrotChain);
    TestTrue(TEXT("Flail roster style resolves to its Bansrot outfit"),
        RegimentHistoricalProfile(TEXT("bansrot_flail")) == S::BansrotFlail);
    Soldier.bansrot = battle::BansrotProfile::Marshal;
    TestTrue(TEXT("The marshal resolves from its independent unit profile"),
        RegimentHistoricalStyle(S::None, Faction, Soldier, Era) == S::BansrotMarshal);

    const S Styles[] = {S::BansrotSword, S::BansrotChain, S::BansrotFlail, S::BansrotMarshal};
    const int32 Heads[] = {1, 3, 2, 3};
    const int32 Eyes[] = {6, 6, 4, 13};
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Styles); ++Index)
    {
        const auto Style = Styles[Index];
        const auto Outfit = BuildRegimentHistoricalDress(Style);
        const auto Proxy = BuildRegimentHistoricalProxy(Style);
        const auto Weapon = BuildRegimentFantasyWeapon(Style);
        TestEqual(TEXT("The rich figure has the portrait's head arrangement"), Outfit.Count(F::DemonHead), Heads[Index]);
        TestEqual(TEXT("The proxy retains all heads"), Proxy.Count(F::DemonHead), Heads[Index]);
        TestEqual(TEXT("The proxy retains the amber eyes"), Proxy.Count(F::DemonEye), Eyes[Index]);
        TestTrue(TEXT("The left animated forearm carries the buckler"),
            RegimentHistoricalDressSegment(Outfit, A::LeftForearm).Count(F::OffhandEquipment) > 0);
        TestTrue(TEXT("The right hand has a corresponding weapon model"), Weapon.Bounds.IsValid != 0);
        TestTrue(TEXT("The demon head replaces the stock face"), RegimentHistoricalHasCustomFace(Style));
        TestTrue(TEXT("The distant figure includes feet at ground level"), FMath::Abs(Proxy.Bounds.Min.Z) < 3.);
    }
    const auto Marshal = BuildRegimentHistoricalProxy(S::BansrotMarshal);
    TestTrue(TEXT("The marshal has a crown, cape and commanding height"),
        Marshal.Count(F::DemonCape) > 0 && Marshal.Count(F::DemonCrown) > 0 &&
        Marshal.Bounds.Max.Z * RegimentHistoricalFigureStature(S::BansrotMarshal) > 350.);
    TestTrue(TEXT("The hooked chain hangs farther than the flail chain"),
        BuildRegimentFantasyWeapon(S::BansrotChain).Count(F::DemonChain) >
        BuildRegimentFantasyWeapon(S::BansrotFlail).Count(F::DemonChain));
    TestTrue(TEXT("The marshal carries the longest sword"),
        BuildRegimentFantasyWeapon(S::BansrotMarshal).Bounds.GetSize().Z >
        BuildRegimentFantasyWeapon(S::BansrotSword).Bounds.GetSize().Z);
    return !HasAnyErrors();
}
#endif
