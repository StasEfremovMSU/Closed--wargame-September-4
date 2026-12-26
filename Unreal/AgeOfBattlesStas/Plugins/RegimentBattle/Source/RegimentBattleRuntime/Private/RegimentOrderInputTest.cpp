#include "RegimentBattleField.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "RegimentTacticalOrders.h"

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTacticalRoleInputTest,
    "RegimentBattle.Tactical.RoleInput",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTacticalRoleInputTest::RunTest(const FString&)
{
    using O = ERegimentPlayerOrder;
    using namespace RegimentTacticalOrders;
    TestTrue(TEXT("M, 3, 4 and 5 select the tactical interaction on each of the three desks"),
        Shortcut(EKeys::M, false) == O::TacticalPlan &&
        Shortcut(EKeys::Three, false) == O::TacticalHold &&
        Shortcut(EKeys::Four, false) == O::TacticalAttack &&
        Shortcut(EKeys::Five, false) == O::TacticalWithdraw);
    TestTrue(TEXT("F chooses front rank, Shift+F chooses rear rank"),
        Shortcut(EKeys::F, false) == O::TacticalLeadFront &&
        Shortcut(EKeys::F, true) == O::TacticalLeadRear);
    TestFalse(TEXT("Tab stays with the command drawer"), Shortcut(EKeys::Tab, false).IsSet());
    TestTrue(TEXT("Headquarters and groups edit geometry. A regiment takes a local hold."),
        IsStaffDraft(3, O::TacticalHold) && IsStaffDraft(2, O::TacticalHold) &&
        !IsStaffDraft(1, O::TacticalHold) && LocalOrder(O::TacticalHold) == O::HoldLine);
    TestTrue(TEXT("A regiment reuses the guarded maneuver, assault and fallback pickers"),
        LocalOrder(O::TacticalPlan) == O::Maneuver &&
        LocalOrder(O::TacticalAttack) == O::MeleeAssault &&
        LocalOrder(O::TacticalWithdraw) == O::Withdraw);
    TestTrue(TEXT("Neither staff role may issue regiment rank orders"),
        !AllowsRankLead(3) && !AllowsRankLead(2) && AllowsRankLead(1));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTacticalFrontGeometryTest,
    "RegimentBattle.Tactical.FrontGeometry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTacticalFrontGeometryTest::RunTest(const FString&)
{
    using namespace RegimentTacticalOrders;
    battle::command::FrontOrder Order;
    TestTrue(TEXT("Vertices preserve drawn order"),
        AddVertex(Order, {0, 0, 0}) && AddVertex(Order, {10, 0, 0}) && AddVertex(Order, {10, 10, 0}));
    TestFalse(TEXT("A double click cannot add a degenerate section"), AddVertex(Order, {10, 10, 0}));
    const auto Position = ClosestSection(Order, {9, 6, 0});
    if (TestTrue(TEXT("A dropped unit projects onto the closest section"), Position.IsSet()))
    {
        TestEqual(TEXT("Second segment"), Position->Segment, uint32(1));
        TestEqual(TEXT("Six metres along that segment"), Position->Fraction, .6f, .001f);
    }
    const auto Left = SideToward(Order, 1, {7, 5, 0});
    const auto Right = SideToward(Order, 1, {15, 5, 0});
    TestTrue(TEXT("Direction is computed from the selected segment, including right-angled fronts"),
        Left == battle::command::FrontSide::Left && Right == battle::command::FrontSide::Right);
    return !HasAnyErrors();
}
#endif
