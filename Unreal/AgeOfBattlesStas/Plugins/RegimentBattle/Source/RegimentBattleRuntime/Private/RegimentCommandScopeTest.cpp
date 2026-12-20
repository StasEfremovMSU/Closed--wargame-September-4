#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentMissionScenario.h"
#include "RegimentBattleField.h"
#include "RegimentOfficerOrders.h"
#include "RegimentStaffOrders.h"
#include "battle/Control.h"
#include "battle/Simulation.h"
#include "battle/command/Runtime.h"
#include "battle/command/Services.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentArmyDragonOrdersTest, "RegimentBattle.OfficerOrders.ArmyDragons",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentArmyDragonOrdersTest::RunTest(const FString&)
{
    using namespace battle::command;
    FMissionPreset Preset;
    if (!TestTrue(TEXT("Load the deployed fantasy figures encounter"),
        RegimentMissionPresets::LoadBuiltIn(MissionFantasyFiguresId, Preset)))
        return false;
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, MakeMissionOpening(Preset),
        EMissionDeployment::AuthoredStart), 12);
    if (!TestTrue(TEXT("The encounter has an army hierarchy"), bool(Created) && Created.value.command_state.has_value()))
        return false;

    auto& World = Created.value;
    const auto& Nodes = World.command_state->hierarchy.nodes;
    const auto Army = std::ranges::find_if(Nodes, [](const auto& Node)
        { return Node.team == 0 && Node.level == Level::Army; });
    const auto Group = std::ranges::find_if(Nodes, [](const auto& Node)
        { return Node.team == 0 && Node.level == Level::Group; });
    if (!TestTrue(TEXT("The allied side has a general and a group commander"),
        Army != Nodes.end() && Group != Nodes.end()))
        return false;

    const auto General = RegimentOfficerOrders::FindOfficer(World, Army->id.value);
    const auto GroupCommander = RegimentOfficerOrders::FindOfficer(World, Group->id.value);
    const battle::RegimentId Fire{uint64(MissionRosterIndex(0, 0) + 1)};
    const battle::RegimentId Ice{uint64(MissionRosterIndex(1, 0) + 1)};
    TestTrue(TEXT("The army commander commands the allied standalone dragon"),
        battle::CanCommandRegiment(World, General, Fire));
    TestFalse(TEXT("The army commander has no authority over the enemy dragon"),
        battle::CanCommandRegiment(World, General, Ice));
    TestFalse(TEXT("A group commander cannot order the army's standalone dragon"),
        battle::CanCommandRegiment(World, GroupCommander, Fire));
    if (!TestTrue(TEXT("Possess the allied army commander"), battle::AcquireControl(World, General) == battle::Status::Ok))
        return false;

    auto* Ally = battle::FindRegiment(World, Fire);
    auto* Enemy = battle::FindRegiment(World, Ice);
    if (!TestNotNull(TEXT("The allied dragon has a regiment"), Ally) ||
        !TestNotNull(TEXT("The enemy dragon has a regiment"), Enemy))
        return false;
    World.scenario.rules.local_player_signals = false;
    World.scenario.obstacles.clear();
    World.scenario.hill.reset();
    const auto PlaceDragon = [&](battle::RegimentState& Regiment, float X, battle::FlightAltitude Altitude)
    {
        Regiment.flight_altitude = Altitude;
        Regiment.pose.position = {X, 0.f, battle::FlightHeight(Altitude)};
        auto* Dragon = battle::FindUnit(World, Regiment.units.front());
        Dragon->pose.position = Regiment.pose.position;
        Dragon->slot.position = Regiment.pose.position;
        for (auto& Slot : Regiment.slots)
            Slot.position = Regiment.pose.position;
    };
    PlaceDragon(*Enemy, 8.f, battle::FlightAltitude::Ground);
    const battle::FlatNavigationService Navigation;
    uint64 Sequence = 1;
    for (const auto Altitude : {battle::FlightAltitude::Ground, battle::FlightAltitude::High})
    {
        PlaceDragon(*Ally, -8.f, Altitude);
        for (const auto Order : {ERegimentPlayerOrder::CommandHold, ERegimentPlayerOrder::CommandAttackNearest})
        {
            std::vector<battle::CommandEnvelope> Commands;
            RegimentStaffOrders::Queue(World, Navigation, Order, {}, {}, {}, Commands, Sequence);
            const auto IsDirect = [](const auto& Entry) { return Entry.command.kind == battle::CommandKind::IssueOrder; };
            const auto Direct = std::ranges::find_if(Commands, IsDirect);
            const bool bHold = Order == ERegimentPlayerOrder::CommandHold;
            const auto Label = FString::Printf(TEXT("Only the allied %s dragon receives the %s order"),
                Altitude == battle::FlightAltitude::Ground ? TEXT("grounded") : TEXT("airborne"),
                bHold ? TEXT("hold") : TEXT("attack"));
            if (!TestEqual(Label, int32(std::ranges::count_if(Commands, IsDirect)), 1))
                continue;
            const auto& Packet = Direct->command;
            TestTrue(TEXT("The packet names the allied dragon and general"),
                Packet.regiment == Fire && Packet.order.recipient == Fire && Packet.unit == General);
            TestTrue(TEXT("The packet uses the requested order"),
                Packet.order.type == (bHold ? battle::OrderType::Hold : battle::OrderType::Attack));
            auto Applied = World;
            const battle::CommandEnvelope Envelope = *Direct;
            if (TestTrue(TEXT("The dragon order enters the simulation"),
                bool(battle::Step(Applied, std::span(&Envelope, 1), {}, Navigation))))
                TestTrue(TEXT("The simulation accepts the general's order as a direct order to the allied dragon"),
                    std::ranges::any_of(Applied.pending_orders, [&](const auto& Pending)
                        { return Pending.recipient == Fire && Pending.player_direct && Pending.type == Packet.order.type; }));
        }
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentOrderLinkTest, "RegimentBattle.OfficerOrders.OrderLink",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentOrderLinkTest::RunTest(const FString&)
{
    using namespace battle::command;
    FMissionPreset Preset;
    Preset.Roster = MakeDefaultMissionRoster();
    const auto Opening = MakeMissionOpening(Preset.Roster, Preset.Terrain, Preset.Field);
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart), 42);
    if (!Created || !Created.value.command_state)
        return false;
    auto& World = Created.value;
    World.scenario.rules.local_player_signals = true;
    const auto& Hierarchy = World.command_state->hierarchy;
    const auto Leaf = std::ranges::find(Hierarchy.nodes, battle::RegimentId{1}, &CommandNode::regiment);
    if (Leaf == Hierarchy.nodes.end())
        return false;
    const auto Group = Leaf->parent;
    const auto Officer = RegimentOfficerOrders::FindOfficer(World, Group.value);
    const auto* Sender = battle::FindUnit(World, Officer);
    if (!Sender || battle::AcquireControl(World, Officer) != battle::Status::Ok)
        return false;
    const auto Members = OwnedRegiments(Hierarchy, Group);
    if (!TestTrue(TEXT("Group has two or more regiments"), Members.size() >= 2))
        return false;
    for (const auto Id : Members)
        for (const auto Unit : battle::FindRegiment(World, Id)->units)
            if (Unit != Officer)
                battle::FindUnit(World, Unit)->pose.position = Sender->pose.position +
                    battle::Vec3{Id == Members.front() ? 2.f : 1000.f, 0.f, 0.f};
    const auto Link = RegimentStaffOrders::DescribeLink(World, Group.value);
    TestTrue(TEXT("Group range counts the reachable regiment and names all recipients"),
        Link.bLimited && Link.Summary.ToString().Contains(TEXT("1 из")) &&
        Link.Details.ToString().Contains(TEXT("вне радиуса")) && Link.Details.ToString().Contains(TEXT("2 м")));
    World.scenario.rules.local_player_signals = false;
    const auto Unrestricted = RegimentStaffOrders::DescribeLink(World, Group.value);
    TestTrue(TEXT("Scenarios without local signals do not show a false distance warning"),
        !Unrestricted.bLimited && !Unrestricted.Summary.IsEmpty() && Unrestricted.Details.IsEmpty());
    const auto Army = std::ranges::find_if(Hierarchy.nodes, [](const auto& Node)
        { return !Node.team && Node.level == Level::Army; });
    if (Army == Hierarchy.nodes.end() ||
        battle::AcquireControl(World, RegimentOfficerOrders::FindOfficer(World, Army->id.value)) != battle::Status::Ok)
        return false;
    const auto Dispatch = RegimentStaffOrders::DescribeLink(World, Group.value);
    TestEqual(TEXT("Only actual courier routes describe an adjutant"),
        Dispatch.Summary.ToString().Contains(TEXT("адъютант")), UsesStaffCourier(World, Army->id, Group));
    TestTrue(TEXT("No destination cannot claim a delivery route"), RegimentStaffOrders::DescribeLink(World, 0).Summary.IsEmpty());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMainAttackOrderTest, "RegimentBattle.OfficerOrders.MainAttack",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMainAttackOrderTest::RunTest(const FString&)
{
    using namespace battle::command;
    FMissionPreset Preset;
    Preset.Roster = MakeDefaultMissionRoster();
    const auto Opening = MakeMissionOpening(Preset.Roster, Preset.Terrain, Preset.Field);
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart), 42);
    if (!TestTrue(TEXT("The mission has a command hierarchy"), bool(Created) && Created.value.command_state.has_value()))
        return false;
    auto& World = Created.value;
    auto& State = *World.command_state;
    const auto Army = std::ranges::find_if(State.hierarchy.nodes, [](const auto& Node)
        { return Node.team == 0 && Node.level == Level::Army; });
    if (Army == State.hierarchy.nodes.end())
        return false;
    const auto General = RegimentOfficerOrders::FindOfficer(World, Army->id.value);
    if (!TestTrue(TEXT("The player can control the army commander"), battle::AcquireControl(World, General) == battle::Status::Ok))
        return false;

    constexpr battle::RegimentId Selected{3};
    constexpr battle::RegimentId OtherSelection{1};
    constexpr battle::RegimentId Enemy{7};
    auto* Target = battle::FindRegiment(World, Enemy);
    const auto* GeneralUnit = battle::FindUnit(World, General);
    if (!Target || !GeneralUnit)
        return false;
    World.scenario.obstacles.clear();
    World.scenario.hill.reset();
    Target->pose.position = GeneralUnit->pose.position + battle::Vec3{12.f, 0.f, 0.f};
    Target->name = "Main attack test target";
    const FString TargetName(TEXT("Main attack test target"));
    for (size_t Index = 0; Index < Target->units.size(); ++Index)
        if (auto* Figure = battle::FindUnit(World, Target->units[Index]))
            Figure->pose.position = Target->pose.position + battle::Vec3{0.f, Index % 2 ? -5.f : 5.f, 0.f};
    const auto MapPoint = Target->pose.position;
    TestTrue(TEXT("Clicking the empty center between the ranks selects their regiment"),
        RegimentStaffOrders::PointedMainAttack(World, Selected, MapPoint).Regiment == Enemy);
    TestFalse(TEXT("Clicking open ground does not redirect the main attack"),
        bool(RegimentStaffOrders::PointedMainAttack(World, Selected, MapPoint + battle::Vec3{0.f, 500.f, 0.f}).Regiment));
    const auto Eye = GeneralUnit->pose.position;
    World.scenario.obstacles.push_back({Eye.x + 5.f, Eye.y - 20.f, Eye.x + 7.f, Eye.y + 20.f, true});
    TestFalse(TEXT("A regiment outside the commander's line of sight cannot be chosen on the map"),
        bool(RegimentStaffOrders::PointedMainAttack(World, Selected, MapPoint).Regiment));
    World.scenario.obstacles.clear();
    std::vector<battle::CommandEnvelope> Commands;
    uint64 Sequence = 1;
    const battle::FlatNavigationService Navigation;
    const battle::RegimentId Protected[] = {Selected};
    const auto Restricted = RegimentStaffOrders::PointedMainAttack(World, Selected, MapPoint, 0., Protected);
    const auto Rejection = RegimentStaffOrders::Queue(World, Navigation, ERegimentPlayerOrder::GeneralMainAttack,
        Selected, {}, Enemy, Commands, Sequence, Protected);
    TestTrue(TEXT("A protected reserve blocks both targeting and dispatch with the same explanation"),
        Restricted.Regiment == Enemy && !Restricted.Blocker.IsEmpty() && Restricted.Blocker.EqualTo(Rejection) &&
        Commands.empty() && Sequence == 1);
    const auto Notice = RegimentStaffOrders::Queue(World, Navigation, ERegimentPlayerOrder::GeneralMainAttack,
        Selected, {}, Enemy, Commands, Sequence);
    if (!TestEqual(TEXT("One main attack is prepared for the selected group"), Commands.size(), size_t(1)))
        return false;
    const auto& Task = Commands.front().command.command_task;
    const auto* Group = FindNode(State.hierarchy, Task.recipient);
    const auto SelectedLeaf = std::ranges::find(State.hierarchy.nodes, Selected, &CommandNode::regiment);
    const auto OtherLeaf = std::ranges::find(State.hierarchy.nodes, OtherSelection, &CommandNode::regiment);
    if (!Group || SelectedLeaf == State.hierarchy.nodes.end() || OtherLeaf == State.hierarchy.nodes.end())
        return false;
    TestTrue(TEXT("The dispatch addresses the selected regiment's group and the clicked enemy"),
        Group->id == SelectedLeaf->parent && Group->id != OtherLeaf->parent && Task.intent.target_regiment == Enemy);
    TestTrue(TEXT("The confirmation names the recipient and the exact enemy"),
        Notice.ToString().Contains(UTF8_TO_TCHAR(Group->name.c_str())) && Notice.ToString().Contains(TargetName));

    auto SubmittedWorld = World;
    if (TestTrue(TEXT("Simulation accepts the prepared main attack"), bool(battle::Step(SubmittedWorld, Commands, {}, Navigation))))
        TestTrue(TEXT("Simulation records the dispatch with the same group and enemy"),
            std::ranges::any_of(SubmittedWorld.command_state->communications.messages, [&](const auto& Message)
            {
                const auto* Received = std::get_if<CommandTask>(&Message.payload);
                return Received && Received->staff_directive == StaffDirective::GeneralMainAttack &&
                    Received->recipient == Group->id && Received->intent.target_regiment == Enemy;
            }));

    auto StaleWorld = World;
    battle::FindRegiment(StaleWorld, Enemy)->panic = true;
    if (TestTrue(TEXT("A stale target does not stop the simulation"), bool(battle::Step(StaleWorld, Commands, {}, Navigation))))
        TestTrue(TEXT("Rejection identifies the enemy that became unavailable before dispatch"),
            std::ranges::any_of(StaleWorld.events, [&](const auto& Event)
            {
                return Event.kind == battle::EventKind::CommandRejected && Event.source == General && Event.regiment == Enemy;
            }));

    auto Older = Task;
    Older.id = {9000};
    Older.recipient = OtherLeaf->parent;
    Older.staff_directive = StaffDirective::GeneralDefend;
    MessageEnvelope OldDispatch;
    OldDispatch.id = {9000};
    OldDispatch.payload = Older;
    OldDispatch.status = DeliveryStatus::Delivered;
    State.communications.messages.push_back(OldDispatch);
    TestTrue(TEXT("The prepared dispatch stays visible during a pause even if another group is selected"),
        RegimentStaffOrders::Latest(World, OtherSelection, Commands).EqualTo(Notice));
    auto NewDispatch = OldDispatch;
    NewDispatch.id = {9001};
    NewDispatch.payload = Task;
    NewDispatch.status = DeliveryStatus::InTransit;
    State.communications.messages.push_back(NewDispatch);
    const auto Receipt = RegimentStaffOrders::Latest(World, OtherSelection).ToString();
    TestTrue(TEXT("The main attack stays visible when another group is selected"),
        Receipt.Contains(UTF8_TO_TCHAR(Group->name.c_str())) && Receipt.Contains(TargetName));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentArmyAdvanceTest, "RegimentBattle.OfficerOrders.ArmyAdvance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentArmyAdvanceTest::RunTest(const FString&)
{
    using namespace battle::command;
    FMissionPreset Preset;
    Preset.Roster = MakeDefaultMissionRoster();
    const auto Opening = MakeMissionOpening(Preset.Roster, Preset.Terrain, Preset.Field);
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart), 42);
    if (!Created || !Created.value.command_state)
        return false;
    auto& World = Created.value;
    const auto& Nodes = World.command_state->hierarchy.nodes;
    const auto Army = std::ranges::find_if(Nodes, [](const auto& Node) { return !Node.team && Node.level == Level::Army; });
    if (Army == Nodes.end() || battle::AcquireControl(World, RegimentOfficerOrders::FindOfficer(World, Army->id.value)) != battle::Status::Ok)
        return false;
    const auto First = std::ranges::find(Nodes, battle::RegimentId{1}, &CommandNode::regiment);
    const auto Third = std::ranges::find(Nodes, battle::RegimentId{3}, &CommandNode::regiment);
    const auto Fifth = std::ranges::find(Nodes, battle::RegimentId{5}, &CommandNode::regiment);
    if (First == Nodes.end() || Third == Nodes.end() || Fifth == Nodes.end())
        return false;
    const battle::Vec3 Point{67.f, -31.f, 0.f};
    const auto Advance = StaffDirective::GeneralAllAdvance;
    TestEqual(TEXT("By default the native planner advances all three wings"),
        PlanStaffOrders(World, World.controlled, Advance, {1}, Point, {}).size(), size_t(3));
    const NodeId Excluded[] = {Third->parent, Fifth->parent};
    const auto Plan = PlanStaffOrders(World, World.controlled, Advance, {1}, Point, {}, Excluded);
    TestTrue(TEXT("Excluded wings occupy no frontage in the native plan"),
        Plan.size() == 1 && Plan.front().command_task.recipient == First->parent &&
        Plan.front().command_task.intent.objective_position == Point);

    auto* Commander = battle::FindUnit(World, RegimentOfficerOrders::FindOfficer(World, Third->parent.value));
    if (!Commander)
        return false;
    Commander->alive = false;
    for (const uint64 Id : {5u, 6u})
        battle::FindRegiment(World, {Id})->units.clear();
    const battle::FlatNavigationService Navigation;
    std::vector<battle::CommandEnvelope> Commands;
    uint64 Sequence = 1;
    RegimentStaffOrders::Queue(World, Navigation, ERegimentPlayerOrder::GeneralAllAdvance, {1}, Point, {}, Commands, Sequence);
    if (!TestTrue(TEXT("Only the wing with troops and a commander receives the advance"),
        Commands.size() == 1 && Commands.front().command.command_task.recipient == First->parent))
        return false;
    TestEqual(TEXT("Neither the leaderless wing nor the destroyed wing shifts the queued target"),
        battle::Distance(Commands.front().command.command_task.intent.objective_position, Point), 0.f);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentArmyReserveEligibilityTest, "RegimentBattle.OfficerOrders.ArmyReserveEligibility",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentArmyReserveEligibilityTest::RunTest(const FString&)
{
    using namespace battle::command;
    using O = ERegimentPlayerOrder;
    FMissionPreset Preset;
    Preset.Roster = MakeDefaultMissionRoster();
    const auto Opening = MakeMissionOpening(Preset.Roster, Preset.Terrain, Preset.Field);
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart), 42);
    if (!Created || !Created.value.command_state)
        return false;
    auto& World = Created.value;
    auto& State = *World.command_state;
    auto& Nodes = State.hierarchy.nodes;
    const auto Army = std::ranges::find_if(Nodes, [](const auto& Node) { return !Node.team && Node.level == Level::Army; });
    if (Army == Nodes.end() || battle::AcquireControl(World, RegimentOfficerOrders::FindOfficer(World, Army->id.value)) != battle::Status::Ok)
        return false;
    for (auto& Node : Nodes)
        if (!Node.team && Node.level == Level::Group)
            Node.sector_role = SectorRole::Reserve;
    for (uint64 Id = 1; Id <= 6; ++Id)
    {
        auto* Regiment = battle::FindRegiment(World, {Id});
        if (!Regiment)
            return false;
        Regiment->pose.position = {float(Id * 10), 0.f, 0.f};
    }
    const battle::RegimentId Protected[] = {{2}};
    const battle::FlatNavigationService Navigation;
    const battle::Vec3 Point{11.f, 0.f, 0.f};
    std::vector<battle::CommandEnvelope> Commands;
    uint64 Sequence = 1;
    const auto Preview = RegimentStaffOrders::PreviewRecipients(World, O::GeneralReinforce, {3}, Protected);
    TestTrue(TEXT("A protected group nearest the origin cannot hide another available reserve"),
        Preview.size() == 1 && Preview.front() == battle::RegimentId{3});
    RegimentStaffOrders::Queue(World, Navigation, O::GeneralReinforce, {3}, Point, {}, Commands, Sequence, Protected);
    const auto Third = std::ranges::find(Nodes, battle::RegimentId{3}, &CommandNode::regiment);
    if (Third == Nodes.end())
        return false;
    TestTrue(TEXT("At the clicked sector the closest eligible group sends its own reserve"),
        Commands.size() == 1 && Commands.front().command.command_task.recipient == Third->parent &&
        Commands.front().command.command_task.intent.target_command == Third->id);
    RegimentOfficerOrders::QueueOrder(World, Navigation, {3}, O::Hold, {}, Commands, Sequence);
    TestTrue(TEXT("A first staff dispatch and a subsequent direct order have distinct consecutive sequences"),
        Commands.size() == 2 && Commands.front().sequence == 1 && Commands.back().sequence == 2 && Sequence == 3);

    Commands.clear();
    RegimentStaffOrders::Queue(World, Navigation, O::GeneralReinforce, {3}, battle::Vec3{30.f, 0.f, 0.f}, {}, Commands, Sequence);
    if (Commands.size() != 1)
        return false;
    auto Task = Commands.front().command.command_task;
    Task.id = {9001};
    auto& Lost = State.communications.messages.emplace_back();
    Lost.id = {9001};
    Lost.sender = Army->id;
    Lost.recipient = Third->parent;
    Lost.payload = Task;
    Lost.status = DeliveryStatus::Lost;
    Commands.clear();
    TestTrue(TEXT("A failed reinforcement with an intact reserve can be retried"),
        !RegimentStaffOrders::PreviewRecipients(World, O::StaffRetry, {4}).empty());
    battle::FindRegiment(World, {3})->units.clear();
    TestTrue(TEXT("Another surviving regiment does not make the lost reserve available for retry"),
        RegimentStaffOrders::PreviewRecipients(World, O::StaffRetry, {4}).empty());
    RegimentStaffOrders::Queue(World, Navigation, O::StaffRetry, {4}, {}, {}, Commands, Sequence);
    TestTrue(TEXT("A retry cannot queue an order to a destroyed reserve"), Commands.empty());

    Task.staff_directive = StaffDirective::GeneralDefend;
    Task.intent.target_command = {};
    Task.status = TaskStatus::Failed;
    Lost.payload = Task;
    Lost.status = DeliveryStatus::Delivered;
    auto Receiver = std::ranges::find(State.nodes, Third->parent, &NodeRuntime::node);
    if (Receiver == State.nodes.end())
        return false;
    Receiver->orders.push_back(Task);
    for (const auto Child : FindNode(State.hierarchy, Third->parent)->children)
    {
        CommandTask Detail;
        Detail.parent_task = Task.id;
        Detail.recipient = Child;
        auto& Message = State.communications.messages.emplace_back();
        Message.payload = Detail;
        Message.status = Child == Third->id ? DeliveryStatus::RecipientUnavailable : DeliveryStatus::Delivered;
    }
    const auto Receipt = RegimentStaffOrders::Latest(World, {4}).ToString();
    TestTrue(TEXT("Partial failure does not claim that the entire group was unavailable"),
        !Receipt.IsEmpty() && !Receipt.Contains(TEXT("нет полка, способного выполнить приказ")));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentIncomingOrderTest, "RegimentBattle.OfficerOrders.ReceivedDispatch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentIncomingOrderTest::RunTest(const FString&)
{
    using namespace battle::command;
    FMissionPreset Preset;
    Preset.Roster = MakeDefaultMissionRoster();
    const auto Opening = MakeMissionOpening(Preset.Roster, Preset.Terrain, Preset.Field);
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart), 42);
    if (!TestTrue(TEXT("The mission has superior and subordinate commands"), bool(Created) && Created.value.command_state.has_value()))
        return false;
    auto& World = Created.value;
    auto& Command = *World.command_state;
    const auto Recipient = std::ranges::find_if(Command.hierarchy.nodes, [](const auto& Node)
    {
        return Node.team == 0 && Node.level == Level::Group;
    });
    if (Recipient == Command.hierarchy.nodes.end())
        return false;
    const auto Officer = RegimentOfficerOrders::FindOfficer(World, Recipient->id.value);
    auto Runtime = std::ranges::find_if(Command.nodes, [&](const auto& Node) { return Node.node == Recipient->id; });
    if (!Officer || Runtime == Command.nodes.end())
        return false;

    World.tick = 40;
    CommandTask Task;
    Task.id = {5000};
    Task.issuer = Recipient->parent;
    Task.recipient = Recipient->id;
    Task.action = TaskKind::Defend;
    Task.status = TaskStatus::Active;
    Task.received_tick = World.tick;
    Runtime->orders.push_back(Task);
    MessageEnvelope Dispatch;
    Dispatch.id = {5001};
    Dispatch.sender = Task.issuer;
    Dispatch.recipient = Task.recipient;
    Dispatch.payload = Task;
    Dispatch.channel = DeliveryChannel::Courier;
    Dispatch.status = DeliveryStatus::InTransit;
    Command.communications.messages.push_back(Dispatch);
    TestFalse(TEXT("A dispatch en route must not appear as a received order"),
        RegimentOfficerOrders::IncomingOrder(World, Officer).has_value());
    Command.communications.messages.back().status = DeliveryStatus::Delivered;
    const auto Arrived = RegimentOfficerOrders::IncomingOrder(World, Officer);
    TestTrue(TEXT("The receiver sees the exact sender, action and courier channel"),
        Arrived && Arrived->Sender == Task.issuer && Arrived->Action == TaskKind::Defend &&
        Arrived->Channel == DeliveryChannel::Courier);
    Command.communications.messages.back().channel = DeliveryChannel::Signal;
    const auto Signal = RegimentOfficerOrders::IncomingOrder(World, Officer);
    TestTrue(TEXT("A direct signal identifies its own channel"), Signal && Signal->Channel == DeliveryChannel::Signal);

    const auto Child = std::ranges::find_if(Command.hierarchy.nodes, [&](const auto& Node)
    {
        return Node.parent == Recipient->id && Node.level == Level::Regiment;
    });
    if (!TestTrue(TEXT("The group has a regiment to command"), Child != Command.hierarchy.nodes.end()))
        return false;
    const auto ChildOfficer = RegimentOfficerOrders::FindOfficer(World, Child->id.value);
    CommandTask Direct;
    Direct.issuer = Recipient->id;
    Direct.recipient = Child->id;
    Direct.action = TaskKind::Defend;
    if (!TestTrue(TEXT("Group command arrives directly"), SubmitTask(World, Direct).status == StubStatus::Ready))
        return false;
    const auto DirectlyReceived = RegimentOfficerOrders::IncomingOrder(World, ChildOfficer);
    TestTrue(TEXT("Direct group commands appear without a communication envelope"), DirectlyReceived &&
        DirectlyReceived->Sender == Direct.issuer && DirectlyReceived->Action == Direct.action &&
        DirectlyReceived->Channel == DeliveryChannel::Signal);
    const auto Army = std::ranges::find_if(Command.hierarchy.nodes, [&](const auto& Node)
    {
        return Node.team == Recipient->team && Node.level == Level::Army;
    });
    if (Army != Command.hierarchy.nodes.end())
    {
        CommandTask Withdraw;
        Withdraw.id = {5002};
        Withdraw.issuer = Army->id;
        Withdraw.author = Army->commander;
        Withdraw.recipient = Recipient->id;
        Withdraw.staff_directive = StaffDirective::GeneralWithdraw;
        Withdraw.priority = battle::PlayerOrderPriority;
        Withdraw.status = TaskStatus::Active;
        Withdraw.received_tick = World.tick;
        if (Recipient->parent == Army->id)
        {
            CommandNode Wing;
            Wing.id = {5003};
            Wing.level = Level::Part;
            Wing.team = Army->team;
            Wing.parent = Army->id;
            Wing.children = {Recipient->id};
            Recipient->parent = Wing.id;
            Command.hierarchy.nodes.push_back(Wing);
        }
        Runtime->orders.push_back(Withdraw);
        const auto GeneralDispatch = RegimentOfficerOrders::IncomingOrder(World, Officer);
        TestTrue(TEXT("Army orders reach a group through an intermediate command"),
            GeneralDispatch && GeneralDispatch->Sender == Withdraw.issuer &&
            GeneralDispatch->StaffDirective == StaffDirective::GeneralWithdraw);
    }
    World.tick += 110;
    TestFalse(TEXT("Old deliveries expire from the alert"), RegimentOfficerOrders::IncomingOrder(World, Officer).has_value());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentCommandScopeTest, "RegimentBattle.OfficerCommandScope",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentCommandScopeTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    Preset.Roster = MakeDefaultMissionRoster();
    const auto Opening = MakeMissionOpening(Preset.Roster, Preset.Terrain, Preset.Field);
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart), 42);
    if (!TestTrue(TEXT("Mission creates its command hierarchy"), bool(Created) && Created.value.command_state.has_value()))
        return false;
    auto& World = Created.value;
    const battle::FlatNavigationService Navigation;
    for (const auto& Node : World.command_state->hierarchy.nodes)
    {
        const auto Unit = RegimentOfficerOrders::FindOfficer(World, Node.id.value);
        if (Node.team != 0)
        {
            TestFalse(TEXT("Enemy commanders cannot be selected"), bool(Unit));
            continue;
        }
        if (!TestTrue(TEXT("Player can possess every friendly command tier"),
            bool(Unit) && battle::AcquireControl(World, Unit) == battle::Status::Ok))
            return false;
        const auto Owned = RegimentOfficerOrders::Regiments(World, Unit);
        if (!TestFalse(TEXT("Command node has living recipients"), Owned.empty()))
            return false;
        std::vector<battle::CommandEnvelope> Direct;
        uint64 DirectSequence = 1;
        RegimentOfficerOrders::QueueOrder(World, Navigation, Owned.front(), ERegimentPlayerOrder::Hold, {}, Direct, DirectSequence);
        const auto Brief = RegimentOfficerOrders::DescribeOrder(World, *battle::FindRegiment(World, Owned.front()), Direct, true);
        TestTrue(TEXT("At every tier a direct order identifies the regiment and waits on pause"),
            Brief.Delivery == ERegimentOrderDelivery::Paused && !Brief.bCourier &&
            !Brief.Recipient.IsEmpty() && !Brief.Action.IsEmpty());
        const auto All = RegimentOfficerOrders::HoldRecipients(World, Owned.front(), false);
        const auto Wing = RegimentOfficerOrders::HoldRecipients(World, Owned.front(), true);
        using battle::command::Level;
        if (Node.level == Level::Regiment)
            TestTrue(TEXT("A regiment captain has only individual orders"), All.empty() && Wing.empty());
        if (Node.level == Level::Group)
            TestTrue(TEXT("Group order targets its two regiments"), All == Owned && All.size() == 2 && Wing.empty());
        if (Node.level == Level::Army)
        {
            TestTrue(TEXT("General can command the whole army"), All == Owned && All.size() == 6);
            TestTrue(TEXT("General can address one distinct subordinate wing"), Wing.size() == 2 && Wing.front() == Owned.front());
            TestTrue(TEXT("Enemy regiment cannot select an army wing"), RegimentOfficerOrders::HoldRecipients(World, {7}, true).empty());
        }
    }
    const auto& Nodes = World.command_state->hierarchy.nodes;
    const auto Army = std::ranges::find_if(Nodes, [](const auto& Node)
        { return Node.team == 0 && Node.level == battle::command::Level::Army; });
    if (Army == Nodes.end() || battle::AcquireControl(World, RegimentOfficerOrders::FindOfficer(World, Army->id.value)) != battle::Status::Ok)
        return false;
    const auto Issuer = Army->commander;
    const auto Wing = RegimentOfficerOrders::HoldRecipients(World, {1}, true);
    std::vector<battle::CommandEnvelope> Commands;
    uint64 Sequence = 1;
    for (const auto Id : Wing)
        RegimentOfficerOrders::QueueOrder(World, Navigation, Id, ERegimentPlayerOrder::Hold, {}, Commands, Sequence);
    if (!TestEqual(TEXT("One command per member of selected wing"), Commands.size(), size_t(2)) ||
        !TestTrue(TEXT("General's orders reach the actual simulation"), bool(battle::Step(World, Commands, {}, Navigation))))
        return false;
    for (const auto Id : Wing)
        TestTrue(TEXT("Order is in transit under the general's identity"), std::ranges::any_of(World.pending_orders,
            [&](const auto& Order) { return Order.issuer == Issuer && Order.recipient == Id && Order.type == battle::OrderType::Hold; }));

    const auto Field = battle::MarchTerrain::OpenField;
    const auto Deployed = MakeMissionOpening(Preset.Roster, Field, Preset.Field);
    auto Staffed = battle::CreateWorld(BuildMissionBattle(Preset.Roster, Deployed, Field,
        EMissionDeployment::AuthoredStart, false, Preset.Field, 0, false, true), 42);
    if (!TestTrue(TEXT("Army with mounted staff deploys"), bool(Staffed)))
        return false;
    auto& StaffWorld = Staffed.value;
    const auto General = RegimentOfficerOrders::FindOfficer(StaffWorld, Army->id.value);
    if (!TestTrue(TEXT("The general with staff can be controlled"),
            battle::AcquireControl(StaffWorld, General) == battle::Status::Ok))
        return false;
    const auto StaffWing = RegimentOfficerOrders::HoldRecipients(StaffWorld, {1}, true);
    Commands.clear();
    if (!TestTrue(TEXT("The general prepares one courier dispatch for the selected wing"),
            RegimentOfficerOrders::QueueStaffHold(StaffWorld, StaffWing, Commands, Sequence).has_value()) ||
        !TestEqual(TEXT("The wing receives a single group-level task"), Commands.size(), size_t(1)))
        return false;
    const auto& SelectedTask = Commands.front().command.command_task;
    const auto& SelectedRegiment = *battle::FindRegiment(StaffWorld, {1});
    const auto Queued = RegimentOfficerOrders::DescribeOrder(StaffWorld, SelectedRegiment, Commands, true);
    TestTrue(TEXT("The courier message is visible while playback is paused"),
        Queued.bCourier && Queued.Delivery == ERegimentOrderDelivery::Paused);
    const auto* Recipient = battle::command::FindNode(StaffWorld.command_state->hierarchy, SelectedTask.recipient);
    if (!TestNotNull(TEXT("The courier has a group recipient"), Recipient))
        return false;
    TestEqual(TEXT("The courier identifies the group it will actually reach"),
        Queued.Recipient.ToString(), FString(UTF8_TO_TCHAR(Recipient->name.c_str())));
    TestTrue(TEXT("Preparing the dispatch does not advance simulation time"), StaffWorld.tick == 0);
    if (!TestTrue(TEXT("Resuming submits the group dispatch"), bool(battle::Step(StaffWorld, Commands, {}, Navigation))))
        return false;
    using namespace battle::command;
    const auto FindDispatch = [&]() -> const MessageEnvelope*
    {
        const auto& Messages = StaffWorld.command_state->communications.messages;
        const auto Dispatch = std::ranges::find_if(Messages, [&](const auto& Message)
        {
            const auto* Task = std::get_if<CommandTask>(&Message.payload);
            return Message.channel == DeliveryChannel::Courier && Task &&
                Task->recipient == SelectedTask.recipient && Task->priority == battle::PlayerOrderPriority;
        });
        return Dispatch == Messages.end() ? nullptr : &*Dispatch;
    };
    const auto* Dispatch = FindDispatch();
    if (!TestNotNull(TEXT("The wing has a real courier dispatch"), Dispatch))
        return false;
    // Deployment may leave riders a short distance from the reporting position.
    for (int32 Tick = 0; Tick < 40 && Dispatch && Dispatch->status == DeliveryStatus::Queued; ++Tick)
    {
        if (!TestTrue(TEXT("The adjutant can reach the general before departing"),
                bool(battle::Step(StaffWorld, {}, {}, Navigation))))
            return false;
        Dispatch = FindDispatch();
    }
    TestTrue(TEXT("The group order is carried by an actual adjutant"),
        Dispatch && Dispatch->status == DeliveryStatus::InTransit && bool(Dispatch->courier));
    TestFalse(TEXT("Sending a wing order never queues direct regiment orders"),
        std::ranges::any_of(StaffWorld.pending_orders, [](const auto& Order)
        {
            return Order.priority == battle::PlayerOrderPriority;
        }));
    auto& RegimentInTransit = *battle::FindRegiment(StaffWorld, {1});
    const auto Traveling = RegimentOfficerOrders::DescribeOrder(StaffWorld, RegimentInTransit, {}, false);
    TestTrue(TEXT("The HUD reports courier transit using the same order view as direct orders"),
        Traveling.bCourier && Traveling.Delivery == ERegimentOrderDelivery::InTransit);

    if (!Dispatch)
        return false;
    auto RetryDispatch = *Dispatch;
    const auto FirstDispatchId = RetryDispatch.id;
    auto& Messages = StaffWorld.command_state->communications.messages;
    const auto FirstDispatch = std::ranges::find(Messages, FirstDispatchId, &MessageEnvelope::id);
    RetryDispatch.id = StaffWorld.command_state->next_message_id;
    RetryDispatch.created_tick = RetryDispatch.delivery_tick = StaffWorld.tick;
    RetryDispatch.status = DeliveryStatus::RecipientUnavailable;
    // An immediate failure can sort before the older dispatch's later arrival time.
    Messages.insert(FirstDispatch, RetryDispatch);
    const auto Undelivered = RegimentOfficerOrders::DescribeOrder(StaffWorld, RegimentInTransit, {}, false);
    TestTrue(TEXT("Courier retry shows the latest dispatch's failure and retains its recipient"),
        Undelivered.bCourier && Undelivered.Delivery == ERegimentOrderDelivery::Unapplied &&
        !Undelivered.OrderDetail.IsEmpty() && Undelivered.Recipient.EqualTo(Traveling.Recipient));

    Messages.erase(std::ranges::find(Messages, RetryDispatch.id, &MessageEnvelope::id));
    const auto DeliveredDispatch = std::ranges::find(Messages, FirstDispatchId, &MessageEnvelope::id);
    DeliveredDispatch->delivery_tick = StaffWorld.tick;
    DeliveredDispatch->status = DeliveryStatus::Delivered;
    RegimentInTransit.order = battle::Order{};
    auto& DeliveredHold = *RegimentInTransit.order;
    DeliveredHold.id = {1};
    DeliveredHold.issuer = SelectedTask.author;
    DeliveredHold.recipient = RegimentInTransit.id;
    DeliveredHold.priority = battle::PlayerOrderPriority;
    DeliveredHold.created_tick = DeliveredHold.delivery_tick = StaffWorld.tick;
    DeliveredHold.status = battle::OrderStatus::Active;
    DeliveredHold.player_direct = true;
    const auto Delivered = RegimentOfficerOrders::DescribeOrder(StaffWorld, RegimentInTransit, {}, false);
    TestTrue(TEXT("A delivered courier order continues to identify the group that received it"),
        Delivered.bCourier && Delivered.Delivery == ERegimentOrderDelivery::Delivered &&
        Delivered.Recipient.EqualTo(Traveling.Recipient));

    Commands.clear();
    RegimentOfficerOrders::QueueOrder(StaffWorld, Navigation, {1}, ERegimentPlayerOrder::HoldLine, {}, Commands, Sequence);
    const auto Retry = RegimentOfficerOrders::DescribeOrder(StaffWorld, RegimentInTransit, Commands, true);
    TestTrue(TEXT("A newer direct order takes precedence over the previous courier dispatch"),
        !Retry.bCourier && Retry.Delivery == ERegimentOrderDelivery::Paused && !Retry.Recipient.EqualTo(Traveling.Recipient));
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentLocalSignalTest, "RegimentBattle.OfficerLocalSignal",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentLocalSignalTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    Preset.Roster = MakeDefaultMissionRoster();
    Preset.Terrain = battle::MarchTerrain::OpenField;
    const auto Opening = MakeMissionOpening(Preset.Roster, Preset.Terrain, Preset.Field);
    auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
    Scenario.rules.local_player_signals = true;
    auto Created = battle::CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("Mission creates a hierarchy for local orders"), bool(Created) && Created.value.command_state.has_value()))
        return false;
    auto& World = Created.value;
    const auto& Nodes = World.command_state->hierarchy.nodes;
    const auto First = std::ranges::find(Nodes, battle::RegimentId{1}, &battle::command::CommandNode::regiment);
    const auto Second = std::ranges::find(Nodes, battle::RegimentId{2}, &battle::command::CommandNode::regiment);
    if (!TestTrue(TEXT("Two friendly command posts exist"), First != Nodes.end() && Second != Nodes.end()))
        return false;
    const auto Captain = RegimentOfficerOrders::FindOfficer(World, First->id.value);
    const auto SecondCaptain = RegimentOfficerOrders::FindOfficer(World, Second->id.value);
    if (!TestTrue(TEXT("The captain can be possessed"),
        bool(Captain) && bool(SecondCaptain) && battle::AcquireControl(World, Captain) == battle::Status::Ok))
        return false;
    auto* Officer = battle::FindUnit(World, Captain);
    auto* OrphanCaptain = battle::FindUnit(World, SecondCaptain);
    TestFalse(TEXT("The neighboring officer retains his own regiment"),
        RegimentOfficerOrders::CanSelectRegiment(World, Captain, {2}));
    OrphanCaptain->alive = false;
    Officer->pose.position.x += 200.f;
    TestTrue(TEXT("A vacant friendly regiment stays selectable across the battlefield"),
        RegimentOfficerOrders::CanSelectRegiment(World, Captain, {2}));
    const auto Signal = battle::AssessLocalSignal(World, Captain, {2});
    if (!TestTrue(TEXT("The core supplies the actual distance and temporary eligibility"),
        Signal.temporary_command && Signal.distance_m > Signal.range_m && bool(Signal.receiver)))
        return false;
    const battle::FlatNavigationService Navigation;
    std::vector<battle::CommandEnvelope> Pending;
    uint64 Sequence = 1;
    const FText TooFar = RegimentOfficerOrders::QueueOrder(World, Navigation, {2}, ERegimentPlayerOrder::Hold,
        {}, Pending, Sequence);
    TestTrue(TEXT("An out-of-range order shows a corrective message without entering the queue"),
        TooFar.EqualTo(RegimentOfficerOrders::LocalSignalBlocker(battle::LocalSignalStatus::OutOfRange)) && Pending.empty());
    const RegimentOfficerOrders::FManeuverRoute Route{.Id = {2}};
    TestTrue(TEXT("Map orders use the same rejection before checking the route"),
        RegimentOfficerOrders::QueueManeuver(World, {&Route, 1}, battle::OrderType::MoveTo,
            battle::MovementPace::March, Pending, Sequence, Navigation).EqualTo(TooFar) && Pending.empty());

    Officer->pose.position = battle::FindUnit(World, Signal.receiver)->pose.position;
    RegimentOfficerOrders::QueueOrder(World, Navigation, {2}, ERegimentPlayerOrder::Hold,
        {}, Pending, Sequence);
    TestTrue(TEXT("Approaching lets the officer command the vacant regiment"),
        Pending.size() == 1 && Pending.front().command.order.recipient == battle::RegimentId{2});
    if (!TestTrue(TEXT("The direct order reaches BattleCore"), bool(battle::Step(World, Pending, {}, Navigation))))
        return false;
    TestTrue(TEXT("BattleCore accepted the order as a direct player command"), std::ranges::any_of(World.pending_orders,
        [&](const auto& Order) { return Order.issuer == First->commander && Order.recipient == battle::RegimentId{2} && Order.player_direct; }));
    return !HasAnyErrors();
}
#endif
