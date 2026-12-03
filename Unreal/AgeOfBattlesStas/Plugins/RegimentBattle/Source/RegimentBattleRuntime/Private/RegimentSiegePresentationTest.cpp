#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "RegimentSiegePresentation.h"
#include "Engine/StaticMesh.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSiegeEquipmentPoseTest, "RegimentBattle.Eras.SiegeEquipmentPose",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSiegeEquipmentPoseTest::RunTest(const FString& Parameters)
{
    using namespace battle;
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
    const auto Ends = RegimentSiegePresentation::BoundLadder(Bounds);
    const auto Ground = Origin + FVector(-900., -500., 0.);
    const auto Transform = [&] { return RegimentSiegePresentation::DeviceTransform(Battle, Ladder, Ground, 0., Bounds); };
    const auto Parked = Transform();
    const auto ParkedFoot = Parked.TransformPosition(Ends.Foot);
    const auto ParkedTip = Parked.TransformPosition(Ends.Tip);
    TestTrue(TEXT("Both ends are above the ground and level in the actual parked mesh"),
        ParkedFoot.Z >= Ground.Z && ParkedTip.Z >= Ground.Z && FMath::IsNearlyEqual(ParkedTip.Z, ParkedFoot.Z, 1.));
    Ladder.phase = SiegeEquipmentPhase::Carrying;
    const auto Carried = Transform();
    TestTrue(TEXT("The carried ladder stays level near the crew's hands"),
        FMath::IsNearlyEqual(Carried.TransformPosition(Ends.Tip).Z, Ground.Z + 108., 5.) &&
        FMath::IsNearlyEqual(Carried.TransformPosition(Ends.Foot).Z, Ground.Z + 108., 5.));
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
        Top.TransformPosition(Ends.Foot).Equals(Ground + FVector(0., 0., Ends.RailRadius), 1.));
    TestTrue(TEXT("Upright ladder reaches its wall's inner lip"),
        FMath::IsNearlyEqual(Top.TransformPosition(Ends.Tip).Z, Ground.Z + 480. + Ends.RailRadius, 1.));

    SiegeEquipmentState Ram;
    Ram.pose.position = {-9.f, 0.f, 0.f};
    Ram.kind = SiegeEquipmentKind::Ram;
    Ram.phase = SiegeEquipmentPhase::Striking;
    Battle.tick = 0;
    const FBox RamBounds(FVector(-120., -270., 0.), FVector(120., 230., 270.));
    const auto RamGround = Origin + FVector(-900., 0., 0.);
    const auto RamTransform = [&] { return RegimentSiegePresentation::DeviceTransform(Battle, Ram, RamGround, 0., RamBounds); };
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

#endif