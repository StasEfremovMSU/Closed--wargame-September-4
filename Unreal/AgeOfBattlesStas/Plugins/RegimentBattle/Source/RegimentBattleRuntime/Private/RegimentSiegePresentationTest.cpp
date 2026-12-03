#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "RegimentSiegePresentation.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSiegeEquipmentPoseTest, "RegimentBattle.Eras.SiegeEquipmentPose",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSiegeEquipmentPoseTest::RunTest(const FString& Parameters)
{
    using namespace battle;
    World Battle;
    Battle.scenario.fortress.emplace().walk_height = 4.8f;
    const FVector Origin(300., 200., 100.);
    SiegeEquipmentState Ladder;
    Ladder.pose.position = {-9.f, -5.f, 0.f};
    Ladder.kind = SiegeEquipmentKind::Ladder;
    Ladder.phase = SiegeEquipmentPhase::Raising;
    constexpr double Alpha = 0.;
    const auto Transform = [&] { return RegimentSiegePresentation::DeviceTransform(Battle, Ladder, Origin, Alpha); };
    const auto Start = Transform();
    Battle.tick = SiegeLadderRaiseTicks / 2;
    const auto Middle = Transform();
    Battle.tick = SiegeLadderRaiseTicks;
    const auto Top = Transform();
    TestTrue(TEXT("Ladder half-way orientation is between carry and wall positions"),
        Start.GetRotation().GetAxisZ().Z < Middle.GetRotation().GetAxisZ().Z &&
        Middle.GetRotation().GetAxisZ().Z < Top.GetRotation().GetAxisZ().Z);
    TestTrue(TEXT("Upright ladder's foot ends at the simulation placement"),
        Top.GetLocation().Equals(Origin + FVector(-900., -500., 0.)));

    SiegeEquipmentState Ram;
    Ram.pose.position = {-9.f, 0.f, 0.f};
    Ram.kind = SiegeEquipmentKind::Ram;
    Ram.phase = SiegeEquipmentPhase::Striking;
    Battle.tick = 0;
    const auto Initial = RegimentSiegePresentation::DeviceTransform(Battle, Ram, Origin, Alpha);
    Battle.tick = SiegeRamImpactTicks;
    const auto Strike = RegimentSiegePresentation::DeviceTransform(Battle, Ram, Origin, Alpha);
    Battle.tick = SiegeRamPeriodTicks - 1;
    const auto Rest = RegimentSiegePresentation::DeviceTransform(Battle, Ram, Origin, Alpha);
    TestTrue(TEXT("Ram advances at the damage tick and recoils afterwards"),
        Strike.GetLocation().X > Initial.GetLocation().X + 20. &&
        Rest.GetLocation().Equals(Initial.GetLocation(), 1.));
    return true;
}

#endif