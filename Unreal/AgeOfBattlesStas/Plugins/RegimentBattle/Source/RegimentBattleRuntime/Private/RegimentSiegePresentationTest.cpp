#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "RegimentSiegePresentation.h"
#include "RegimentGameModules.h"
#include "RegimentHillPresentation.h"
#include "RegimentMissionScenario.h"
#include "RegimentPalaepaphosEarthworks.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Control.h"
#include "battle/Simulation.h"
THIRD_PARTY_INCLUDES_END

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSiegeEquipmentPoseTest, "RegimentBattle.Eras.SiegeEquipmentPose",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSiegeEquipmentPoseTest::RunTest(const FString& Parameters)
{
    using namespace battle;
    using namespace RegimentSiegePresentation;
    World Battle;
    Battle.scenario.fortress.emplace().walk_height = 4.8f;
    const FVector Origin(300., 200., 100.);
    const auto* Mesh = LoadObject<UStaticMesh>(nullptr, RegimentSiegePresentation::LadderAsset);
    if (!TestNotNull(TEXT("The actual cooked exterior-ladder asset loads"), Mesh))
        return false;
    const auto Bounds = Mesh->GetBoundingBox();
    SiegeEquipmentState Ladder;
    Ladder.pose.position = {-9.f, -5.f, 0.f};
    Ladder.kind = SiegeEquipmentKind::Ladder;
    Ladder.phase = SiegeEquipmentPhase::Parked;
    const auto Ground = Origin + FVector(-900., -500., 0.);
    const auto FlatGroundZ = [&Origin](const FVector&) { return Origin.Z; };
    const auto Transform = [&] { return DeviceTransform(Battle, Ladder, Origin, Ground, 0., Bounds, FlatGroundZ); };
    const auto Parked = Transform();
    const auto ParkedFoot = Parked.TransformPosition(LadderRailFoot);
    const auto ParkedTip = Parked.TransformPosition(LadderRailTip);
    TestTrue(TEXT("Both ends are above the ground and level in the actual parked mesh"),
        ParkedFoot.Z >= Ground.Z && ParkedTip.Z >= Ground.Z && FMath::IsNearlyEqual(ParkedTip.Z, ParkedFoot.Z, 1.));
    Ladder.phase = SiegeEquipmentPhase::Carrying;
    const auto Carried = Transform();
    TestTrue(TEXT("The carried ladder stays level near the crew's hands"),
        FMath::IsNearlyEqual(Carried.TransformPosition(LadderRailTip).Z, Ground.Z + 108., 5.) &&
        FMath::IsNearlyEqual(Carried.TransformPosition(LadderRailFoot).Z, Ground.Z + 108., 5.));
    Ladder.phase = SiegeEquipmentPhase::Raising;
    const auto Start = Transform();
    Battle.tick = SiegeLadderRaiseTicks / 2;
    const auto Middle = Transform();
    Battle.tick = SiegeLadderRaiseTicks;
    const auto Top = Transform();
    TestTrue(TEXT("Ladder half-way orientation is between carry and wall positions"),
        Start.GetRotation().GetAxisZ().Z < Middle.GetRotation().GetAxisZ().Z &&
        Middle.GetRotation().GetAxisZ().Z < Top.GetRotation().GetAxisZ().Z);
    TestTrue(TEXT("Upright ladder's foot ends at the simulation placement"),
        Top.TransformPosition(LadderRailFoot).Equals(Ground + FVector(0., 0., LadderRailEnvelope), 1.));

    SiegeEquipmentState Ram;
    Ram.pose.position = {-9.f, 0.f, 0.f};
    Ram.kind = SiegeEquipmentKind::Ram;
    Ram.phase = SiegeEquipmentPhase::Striking;
    Battle.tick = 0;
    const FBox RamBounds(FVector(-120., -270., 0.), FVector(120., 230., 270.));
    const auto RamGround = Origin + FVector(-900., 0., 0.);
    const auto RamTransform = [&] { return DeviceTransform(Battle, Ram, Origin, RamGround, 0., RamBounds, FlatGroundZ); };
    const auto Initial = RamTransform();
    Battle.tick = SiegeRamImpactTicks;
    const auto Strike = RamTransform();
    Battle.tick = SiegeRamPeriodTicks - 1;
    const auto Rest = RamTransform();
    TestTrue(TEXT("Ram advances at the damage tick and recoils afterwards"),
        Strike.GetLocation().X > Initial.GetLocation().X + 20. &&
        Rest.GetLocation().Equals(Initial.GetLocation(), 1.));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPalaepaphosLadderGeometryTest,
    "RegimentBattle.Eras.PalaepaphosLadderGeometry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPalaepaphosLadderGeometryTest::RunTest(const FString&)
{
    using namespace battle;
    const MarchField Field{200, 122};
    constexpr auto Map = MarchTerrain::Palaepaphos;
    World Battle;
    Battle.scenario.fortress = MarchFortressLayout(Field, Map);
    auto& Fort = *Battle.scenario.fortress;
    Battle.scenario.siege_segments = MarchFortressSegments(Fort);
    const auto Areas = MarchTerrainAreas(Map, Field);
    const auto Ramp = std::ranges::find(Areas, TerrainFeature::RedoubtRamp, &Obstacle::feature);
    if (!TestTrue(TEXT("The stock field contains the Marcello ditch"), Ramp != Areas.end()))
        return false;
    const auto* Mesh = LoadObject<UStaticMesh>(nullptr, RegimentSiegePresentation::LadderAsset);
    const auto* WallMesh = LoadObject<UStaticMesh>(nullptr,
        TEXT("/BattleScenery/Meshes/AntiqueFortress/FortWall.FortWall"));
    if (!TestNotNull(TEXT("The siege ladder loads"), Mesh) || !TestNotNull(TEXT("The fortress wall loads"), WallMesh))
        return false;

    const auto GroundMesh = BuildRegimentGroundMesh(nullptr, 100. * Field.HalfWidth(), 100. * Field.HalfHeight(),
        Areas, false, false, true);
    const UE::Geometry::FDynamicMeshAABBTree3 GroundTree(&GroundMesh, true);
    const FVector Origin(350., 32000., 75.);
    const auto GroundZ = [&](const FVector& WorldPoint)
    {
        const auto Point = WorldPoint - Origin;
        double Time = 0.;
        int32 Triangle = INDEX_NONE;
        if (GroundTree.FindNearestHitTriangle(FRay3d({Point.X, Point.Y, 1000.}, -FVector::UpVector),
            Time, Triangle))
            return Origin.Z + 1000. - Time;
        AddError(TEXT("Ladder point is off the rendered field"));
        return Origin.Z;
    };
    SiegeEquipmentState Ladder;
    Ladder.kind = SiegeEquipmentKind::Ladder;
    Ladder.pose.position = {std::lerp(Ramp->min_x, Ramp->max_x, .25f),
                            std::lerp(Ramp->min_y, Ramp->max_y, .5f), 0.f};
    const auto TerrainZ = [&](const FVector& Point)
    {
        return Origin.Z + RegimentPalaepaphosReliefCm(Areas, FVector2D(Point - Origin));
    };
    const auto Transform = [&]
    {
        FVector Ground = RegimentTerrainLocation(Ladder.pose.position, Origin, nullptr);
        Ground.Z = TerrainZ(Ground);
        return RegimentSiegePresentation::DeviceTransform(Battle, Ladder, Origin, Ground, 0., Mesh->GetBoundingBox(),
            TerrainZ);
    };
    const auto Parked = Transform();
    const auto &Vertices = Mesh->GetRenderData()->LODResources[0].VertexBuffers.PositionVertexBuffer;
    double LeastClearance = TNumericLimits<double>::Max();
    for (uint32 Index = 0; Index < Vertices.GetNumVertices(); ++Index)
    {
        const auto Wood = Parked.TransformPosition(FVector(Vertices.VertexPosition(Index)));
        LeastClearance = FMath::Min(LeastClearance, Wood.Z - GroundZ(Wood));
    }
    TestTrue(FString::Printf(TEXT("The rendered ladder stays visible over the ditch (clearance %.1f cm)"), LeastClearance),
        LeastClearance >= -3. && LeastClearance <= 24.);

    const auto Segment = std::ranges::find_if(Battle.scenario.siege_segments, [&](const auto& Entry)
    {
        return Entry.kind == SiegeSegmentKind::Wall && Entry.bounds.min_x == Fort.center.x - Fort.half_width - Fort.wall_half_thickness &&
            Entry.bounds.max_x - Entry.bounds.min_x < 2. && Entry.bounds.max_y < Fort.gate_y_offset;
    });
    if (!TestTrue(TEXT("A west wall segment is available outside the offset gate"), Segment != Battle.scenario.siege_segments.end()))
        return false;
    const auto& Box = Segment->bounds;
    const float WallX = .5f * (Box.min_x + Box.max_x);
    Ladder.pose.position = {WallX - SiegeExteriorLadderRunM, .5f * (Box.min_y + Box.max_y), 0.f};
    Ladder.phase = SiegeEquipmentPhase::Emplaced;
    Ladder.siege_segment = uint32(Segment - Battle.scenario.siege_segments.begin()) + 1;
    const auto Raised = Transform();
    const auto Foot = Raised.TransformPosition(FVector(0., 0., 1.2));
    const auto Tip = Raised.TransformPosition(FVector(0., -164., 612.));
    const double Battlement = Origin.Z + WallMesh->GetBoundingBox().Max.Z * (Fort.walk_height / 4.8);
    TestTrue(TEXT("The emplaced ladder's rail foot meets the exterior ground"),
        FMath::Abs(Foot.Z - GroundZ(Foot)) <= 20.);
    TestTrue(FString::Printf(TEXT("The ladder reaches over the wall's battlement (tip %.1f cm, crest %.1f cm)"), Tip.Z, Battlement),
        Tip.Z > Battlement && Tip.X >= Origin.X + 100. * Box.min_x - 8.);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPalaepaphosLadderAssaultTest,
    "RegimentBattle.Eras.PalaepaphosLadderAssault",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPalaepaphosLadderAssaultTest::RunTest(const FString&)
{
    using namespace battle;
    const auto Items = RegimentGameModules::PlayablePresets(TEXT("ancient"), FString{});
    const auto* Item = Items.FindByPredicate([](const auto& Entry) { return Entry.Id == MissionPalaepaphosId; });
    FMissionPreset Preset;
    FText Error;
    if (!TestTrue(TEXT("The real Palaepaphos preset loads through the Antiquity menu"),
        Item && RegimentGameModules::LoadPlayable(TEXT("ancient"), FString{}, *Item, Preset, Error)))
        return false;
    const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
    auto Created = CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("The stock siege starts"), bool(Created)))
        return false;
    auto& World = Created.value;
    const auto Ladder = std::ranges::find(World.siege_equipment, SiegeEquipmentKind::Ladder, &SiegeEquipmentState::kind);
    if (!TestTrue(TEXT("The attackers have an initially parked ladder"),
        Ladder != World.siege_equipment.end() && Ladder->phase == SiegeEquipmentPhase::Parked))
        return false;
    const auto InitialPosition = Ladder->pose.position;
    auto Grid = MakeMissionNavigation(Scenario.obstacles, Preset.Field);
    bool bCarried = false, bRaised = false, bDeckStrike = false;
    TSet<uint64> Landed;
    for (int32 TickIndex = 0; TickIndex < 3600 && !bDeckStrike && World.outcome == BattleOutcome::Running; ++TickIndex)
    {
        const auto ObstacleCount = World.scenario.obstacles.size();
        if (!TestTrue(TEXT("The unassisted battle steps"), bool(Step(World, {}, {}, Grid))))
            return false;
        if (World.scenario.obstacles.size() != ObstacleCount)
            Grid = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
        bCarried |= Ladder->phase == SiegeEquipmentPhase::Carrying &&
            Distance(Ladder->pose.position, InitialPosition) > 5.f;
        bRaised |= Ladder->phase == SiegeEquipmentPhase::Emplaced && SiegeSegmentIntact(World, Ladder->siege_segment);
        if (bRaised && Ladder->phase == SiegeEquipmentPhase::Emplaced)
            for (const auto Id : Ladder->crew)
                if (const auto* Soldier = FindUnit(World, Id); Soldier && Soldier->alive &&
                    UnitTeam(World, *Soldier) != Scenario.fortress->defending_team &&
                    FMath::IsNearlyEqual(Soldier->pose.position.z, Scenario.fortress->walk_height, .01f) &&
                    CanStandOnFortressDeck(World, Soldier->pose.position))
                    Landed.Add(Id.value);
        bDeckStrike = std::ranges::any_of(World.events, [&](const auto& Event)
        {
            return Event.kind == EventKind::Hit && !Event.projectile && Landed.Contains(Event.source.value);
        });
    }
    TestTrue(TEXT("Persian infantry autonomously pick up and carry the ladder"), bCarried);
    TestTrue(TEXT("The crew raises the ladder against an intact segment"), bRaised);
    TestFalse(TEXT("At least one living Persian ladder carrier lands on the wall walk"), Landed.IsEmpty());
    TestTrue(TEXT("A soldier from the ladder fights on the wall"), bDeckStrike);
    return !HasAnyErrors();
}

#endif
