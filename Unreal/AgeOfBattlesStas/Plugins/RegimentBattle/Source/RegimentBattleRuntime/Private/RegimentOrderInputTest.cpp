#include "RegimentBattleField.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentOfficerTargetInputTest,
    "RegimentBattle.Officer.TargetInput",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentOfficerTargetInputTest::RunTest(const FString&)
{
    using Order = ERegimentPlayerOrder;
    using Target = ERegimentOrderTarget;
    TestTrue(TEXT("Stationary fire requires an enemy regiment"), RegimentOrderTarget(Order::Attack) == Target::Enemy);
    TestTrue(TEXT("Detached screen targeting uses the same enemy picker"), RegimentOrderTarget(Order::FireScreen) == Target::Enemy);
    TestTrue(TEXT("The firing position order picks terrain"), RegimentOrderTarget(Order::MoveToFirePosition) == Target::Frontage);
    TestTrue(TEXT("A battery target can be a point"), RegimentOrderTarget(Order::FireArea) == Target::Point);
    TestTrue(TEXT("Assault and pursuit require intentional enemy selection"),
        RegimentOrderTarget(Order::MeleeAssault) == Target::Enemy && RegimentOrderTarget(Order::Pursue) == Target::Enemy);
    TestTrue(TEXT("Staff attack targets an enemy while establishing a line selects a position"),
        RegimentOrderTarget(Order::GeneralMainAttack) == Target::Enemy &&
        RegimentOrderTarget(Order::GeneralReinforce) == Target::Point && RegimentOrderTarget(Order::GroupLine) == Target::Point);
    TestTrue(TEXT("Support, advance, and wait can all be assigned around the same enemy"),
        RegimentOrderTarget(Order::GroupAssault) == Target::Enemy &&
        RegimentOrderTarget(Order::GroupAssaultAdvance) == Target::Enemy &&
        RegimentOrderTarget(Order::GroupAssaultWait) == Target::Enemy);
    TestTrue(TEXT("Group and army tasks require their respective tiers"),
        RegimentOrderCommandTier(Order::GroupLine) == 2 && RegimentOrderCommandTier(Order::GeneralReinforce) == 3);
    TestTrue(TEXT("Immediate orders do not arm the picker"),
        RegimentOrderTarget(Order::Hold) == Target::None && RegimentOrderTarget(Order::CeaseFire) == Target::None);
    TestTrue(TEXT("The maneuver hotkey opens the map for generals and keeps the group maneuver for group commanders"),
        RegimentHigherManeuverShortcut(3) == Order::GeneralAdvanceLine &&
        RegimentUsesOrderOverview(3, RegimentHigherManeuverShortcut(3)) &&
        RegimentHigherManeuverShortcut(2) == Order::GroupManeuver &&
        !RegimentUsesOrderOverview(2, RegimentHigherManeuverShortcut(2)));
    TestTrue(TEXT("Terrain and frontage orders use the map while immediate orders and direct attacks keep the officer view"),
        RegimentUsesOrderOverview(3, Order::GeneralDefend) && RegimentUsesOrderOverview(3, Order::GeneralReinforce) &&
        RegimentUsesOrderOverview(3, Order::GeneralWithdraw) && RegimentUsesOrderOverview(3, Order::GeneralAllAdvance) &&
        RegimentUsesOrderOverview(3, Order::Maneuver) && !RegimentUsesOrderOverview(1, Order::Maneuver) &&
        !RegimentUsesOrderOverview(3, Order::Hold) && !RegimentUsesOrderOverview(3, Order::Attack));
    TestTrue(TEXT("The general selects the main attack target from the map"),
        RegimentUsesOrderOverview(3, Order::GeneralMainAttack));
    return true;
}
#endif
