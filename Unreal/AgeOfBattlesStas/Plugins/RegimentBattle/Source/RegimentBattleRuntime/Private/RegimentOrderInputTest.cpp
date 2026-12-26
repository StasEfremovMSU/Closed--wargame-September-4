#include "RegimentBattleField.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "RegimentTacticalOrders.h"
#include "RegimentOfficerOrders.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Formation.h"
#include "battle/Simulation.h"
#include <algorithm>
THIRD_PARTY_INCLUDES_END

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTacticalCorridorPreviewTest,
    "RegimentBattle.Tactical.CorridorPreview",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTacticalCorridorPreviewTest::RunTest(const FString&)
{
    using namespace RegimentOfficerOrders;
    battle::Scenario Scenario;
    Scenario.rules.tactical_command = true;
    Scenario.rules.regiment_tactics = Scenario.rules.local_melee = true;
    Scenario.field_bounds = battle::TerrainFieldBounds{22.f, 8.f};
    Scenario.obstacles = {{-2.f, -8.f, 2.f, -1.7f}, {-2.f, 1.7f, 2.f, 8.f}};

    battle::RegimentSpec March;
    March.id = {1};
    March.pose.position = {-13.f, -1.6f, 0.f};
    March.formation = {6, 1.f, .25f};
    Scenario.regiments.push_back(March);
    for (uint64 Id = 1; Id <= 12; ++Id)
    {
        battle::UnitSpec Soldier;
        Soldier.id = {Id};
        Soldier.regiment = March.id;
        Soldier.pose = March.pose;
        Scenario.units.push_back(Soldier);
    }
    Scenario.officers.push_back({{1}, {1}, 1});

    battle::RegimentSpec Enemy;
    Enemy.id = {2};
    Enemy.team = 1;
    Enemy.pose.position = {-19.f, 6.f, 0.f};
    Enemy.formation = {1, 1.f, .25f};
    Scenario.regiments.push_back(Enemy);
    battle::UnitSpec EnemySoldier;
    EnemySoldier.id = {13};
    EnemySoldier.regiment = Enemy.id;
    EnemySoldier.pose = Enemy.pose;
    Scenario.units.push_back(EnemySoldier);

    auto Created = battle::CreateWorld(Scenario, 2);
    if (!TestTrue(TEXT("Create the field"), bool(Created)))
        return false;
    auto& World = Created.value;
    if (!TestTrue(TEXT("Take command of the marching regiment"), battle::AcquireControl(World, {1}) == battle::Status::Ok))
        return false;
    const battle::GridNavigationService Navigation(Scenario.obstacles, .5f, 89, 33, {-22.f, -8.f, 0.f});
    const battle::Vec3 Destination{13.f, .8f, 0.f};
    const auto Plot = [&] { return PreviewManeuver(World, Navigation, March.id, Destination, {}, false); };
    const auto Routes = Plot();
    if (!TestTrue(TEXT("An ungrouped click previews the pass"), Routes.size() == 1 && Routes.front().bReachable))
        return false;

    auto* Adversary = battle::FindRegiment(World, Enemy.id);
    auto* Scout = battle::FindUnit(World, EnemySoldier.id);
    Adversary->pose.position = {0.f, 0.f, 0.f};
    Scout->pose.position = Adversary->pose.position;
    const auto Occupied = Plot();
    TestTrue(TEXT("Changing an enemy position does not change the plotted route"),
        Occupied.size() == 1 && Occupied.front().bReachable && Occupied.front().Path == Routes.front().Path);
    Adversary->pose = Enemy.pose;
    Scout->pose = EnemySoldier.pose;

    const auto Drag = PreviewManeuver(World, Navigation, March.id, Destination - battle::Vec3{0.f, 2.75f, 0.f},
        Destination + battle::Vec3{0.f, 2.75f, 0.f}, false);
    std::vector<battle::CommandEnvelope> Commands;
    uint64 Sequence = 1;
    if (!TestTrue(TEXT("The drag preserves the chosen six-file width and explains that it cannot reach the post"),
        Drag.size() == 1 && Drag.front().Columns == 6u && Drag.front().bFrontageBlocked && !Drag.front().bReachable))
        return false;
    QueueManeuver(World, Drag, battle::OrderType::MoveTo, battle::MovementPace::March, Commands, Sequence, Navigation);
    TestTrue(TEXT("A blocked explicit width does not queue a different order"), Commands.empty());

    QueueManeuver(World, Routes, battle::OrderType::MoveTo, battle::MovementPace::March, Commands, Sequence, Navigation);
    if (!TestTrue(TEXT("The click queues a move without prescribing columns"),
        Commands.size() == 1 && !Commands.front().command.order.move_columns))
        return false;

    const auto* Regiment = battle::FindRegiment(World, March.id);
    bool bSawColumn = false;
    for (int32 Tick = 0; Tick < 600; ++Tick)
    {
        if (!TestTrue(TEXT("Execute the queued maneuver"), bool(battle::Step(World, Commands, {}, Navigation))))
            return false;
        Commands.clear();
        bSawColumn |= Regiment->formation.columns < March.formation.columns;
        if (Regiment->order && Regiment->order->status == battle::OrderStatus::Completed)
            break;
    }
    TestTrue(TEXT("The previewed move passes in column and deploys at the selected point"),
        bSawColumn && Regiment->order && Regiment->order->status == battle::OrderStatus::Completed &&
        Regiment->formation == March.formation && battle::Distance(Regiment->pose.position, Destination) < .02f);

    auto DenseScenario = Scenario;
    DenseScenario.regiments.front().formation.body_radius_m = .5f;
    auto Dense = battle::CreateWorld(DenseScenario, 2);
    if (!TestTrue(TEXT("Create a formation with bodies touching across its files"),
        Dense && battle::AcquireControl(Dense.value, {1}) == battle::Status::Ok))
        return false;
    const auto DenseRoutes = PreviewManeuver(Dense.value, Navigation, March.id, Destination, {}, false);
    TestTrue(TEXT("A formation with zero clearance cannot fold at the corridor"),
        DenseRoutes.size() == 1 && !DenseRoutes.front().bReachable);

    // Start the regiment at the spacing of its authored travel column while
    // keeping the broad frontage that needs to fold at the corridor.
    Scenario.regiments.front().formation.spacing_m = 1.25f;
    const auto AuthoredColumn = battle::TravelColumnFormation(Scenario.regiments.front().formation);
    auto StartingLine = Scenario.regiments.front().formation;
    StartingLine.spacing_m = AuthoredColumn.spacing_m;
    auto Pinned = battle::CreateWorld(Scenario, 2);
    if (!TestTrue(TEXT("Start a second crossing with the matching authored column"),
        Pinned && battle::ReformRegiment(Pinned.value, March.id, StartingLine) == battle::Status::Ok &&
        battle::AcquireControl(Pinned.value, {1}) == battle::Status::Ok))
        return false;
    auto& PinWorld = Pinned.value;
    const auto PinRoutes = PreviewManeuver(PinWorld, Navigation, March.id, Destination, {}, false);
    QueueManeuver(PinWorld, PinRoutes, battle::OrderType::MoveTo, battle::MovementPace::March, Commands, Sequence, Navigation);
    if (!TestEqual(TEXT("Queue the second crossing"), Commands.size(), size_t(1)))
        return false;
    const auto* PinRegiment = battle::FindRegiment(PinWorld, March.id);
    for (int32 Tick = 0; Tick < 80 && !PinRegiment->march_corridor; ++Tick)
    {
        if (!battle::Step(PinWorld, Commands, {}, Navigation))
            return false;
        Commands.clear();
    }
    if (!TestTrue(TEXT("The automatic column matches the authored selection"),
        PinRegiment->march_corridor && PinRegiment->formation == AuthoredColumn))
        return false;

    QueueOrder(PinWorld, Navigation, March.id, ERegimentPlayerOrder::Column, {}, Commands, Sequence);
    if (!TestTrue(TEXT("Selecting the current automatic formation queues an explicit reform"),
        Commands.size() == 1 && Commands.front().command.kind == battle::CommandKind::ReformRegiment &&
        Commands.front().command.formation == AuthoredColumn))
        return false;
    QueueOrder(PinWorld, Navigation, March.id, ERegimentPlayerOrder::Column, {}, Commands, Sequence);
    TestEqual(TEXT("Selecting the same pending reform does not queue a duplicate"), Commands.size(), size_t(1));
    const auto GatheringPose = PinRegiment->pose;
    if (!TestTrue(TEXT("The explicit choice fixes the selected column"),
        battle::Step(PinWorld, Commands, {}, Navigation) && PinRegiment->formation == AuthoredColumn))
        return false;
    Commands.clear();
    const auto StillGathering = [&]
    {
        return std::ranges::any_of(PinRegiment->units, [&](battle::UnitId Id)
        {
            const auto* Unit = battle::FindUnit(PinWorld, Id);
            return Unit->alive && Unit->control != battle::ControlMode::PlayerControlled &&
                !battle::IsAtFormationPost(*PinRegiment, *Unit);
        });
    };
    if (StillGathering())
        TestTrue(TEXT("The pinned column keeps its anchor stationary while soldiers form up"),
            PinRegiment->march_corridor && PinRegiment->march_corridor->forming &&
            PinRegiment->march_corridor->deploy_columns == AuthoredColumn.columns &&
            PinRegiment->pose == GatheringPose);
    for (int32 Tick = 0; Tick < 600; ++Tick)
    {
        if (PinRegiment->order && PinRegiment->order->status == battle::OrderStatus::Completed)
            break;
        if (!battle::Step(PinWorld, {}, {}, Navigation))
            return false;
    }
    TestTrue(TEXT("The pinned column completes the crossing at the authored width"),
        !PinRegiment->march_corridor && PinRegiment->formation == AuthoredColumn &&
        PinRegiment->order && PinRegiment->order->status == battle::OrderStatus::Completed &&
        battle::Distance(PinRegiment->pose.position, Destination) < .02f);
    return !HasAnyErrors();
}
#endif
