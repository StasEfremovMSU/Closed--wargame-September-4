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
    return true;
}
#endif
