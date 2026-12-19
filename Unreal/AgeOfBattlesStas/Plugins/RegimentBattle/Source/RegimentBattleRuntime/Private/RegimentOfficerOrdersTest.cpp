#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentBattleField.h"
#include "RegimentMissionScenario.h"
#include "RegimentOfficerOrders.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
#include "battle/Officers.h"
#include "battle/Simulation.h"
THIRD_PARTY_INCLUDES_END

namespace
{
battle::World MakeOfficerOrderWorld()
{
    battle::Scenario Scenario;
    const auto AddRegiment = [&](uint64 Id, int32 Team, float X, float Y)
    {
        battle::RegimentSpec Regiment;
        Regiment.id = {Id};
        Regiment.team = Team;
        Regiment.pose.position = {X, Y, 0.f};
        Regiment.formation = {2, 2.f, .3f};
        Regiment.rally_point = {X - 12.f, Y, 0.f};
        if (Team == 0)
            Regiment.skirmisher_count = 1;
        Scenario.regiments.push_back(Regiment);
        for (uint64 Index = 0; Index < 2; ++Index)
        {
            battle::UnitSpec Unit;
            Unit.id = {Id * 10 + Index};
            Unit.regiment = Regiment.id;
            Unit.pose = Regiment.pose;
            Unit.archer = Team == 0 && Index == 1;
            Scenario.units.push_back(Unit);
        }
        Scenario.officers.push_back({{Id}, {Id * 10}, 1});
    };
    Scenario.rules.local_melee = true;
    Scenario.rules.regiment_tactics = true;
    AddRegiment(1, 0, 0.f, 0.f);
    AddRegiment(2, 1, 9.f, 0.f);
    AddRegiment(3, 1, 20.f, 24.f);
    return battle::CreateWorld(Scenario, 42).value;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentOfficerOrdersTest, "RegimentBattle.OfficerOrders.Execution",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDispersedFireTargetTest, "RegimentBattle.OfficerOrders.DispersedFireTarget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDispersedFireTargetTest::RunTest(const FString&)
{
    using namespace RegimentOfficerOrders;
    auto World = MakeOfficerOrderWorld();
    if (!TestTrue(TEXT("The fixture acquires the officer"), battle::AcquireControl(World, {10}) == battle::Status::Ok))
        return false;
    auto* Recipient = battle::FindRegiment(World, {1});
    auto* Dispersed = battle::FindRegiment(World, {3});
    auto* Shooter = battle::FindUnit(World, {11});
    auto* Vanguard = battle::FindUnit(World, {30});
    Shooter->pose.position = {0.f, 0.f, 0.f};
    Shooter->pose.yaw = 0.f;
    Shooter->weapon.range = 23.f;
    Dispersed->pose.position = {90.f, 8.f, 0.f};
    battle::FindUnit(World, {31})->pose.position = Dispersed->pose.position;
    Vanguard->pose.position = {15.f, 8.f, 0.f};
    const FVector TerrainHit(15., 9., 0.);
    const auto Pick = PointedEnemyRay(World, TerrainHit + FVector(0., 0., 100.), FVector(0., 0., -1.), TerrainHit);
    if (!TestTrue(TEXT("A ground click beside the visible vanguard designates the distant-center regiment"),
        Pick && Pick->Regiment == Dispersed->id))
        return false;
    const battle::FlatNavigationService Navigation;
    std::vector<battle::CommandEnvelope> Pending;
    uint64 Sequence = 1;
    QueueOrder(World, Navigation, Recipient->id, ERegimentPlayerOrder::Attack, Pick->Point,
        Pending, Sequence, {}, Pick->Regiment, false, Pick->Unit);
    if (!TestTrue(TEXT("Confirming the designation queues fire against the actual regiment"),
        Pending.size() == 1 && Pending[0].command.fire_directive.target == Dispersed->id))
        return false;
    Recipient->manual_fire_control = true;
    Recipient->fire_directive = Pending[0].command.fire_directive;
    TestTrue(TEXT("The in-range vanguard makes the selected regiment a valid firing target"),
        battle::AssessRegimentFireDirective(World, Recipient->id) == battle::RegimentFireStatus::Ready);
    Vanguard->pose.position.x = 36.f;
    TestTrue(TEXT("Once the last reachable body leaves, the fire status correctly reports out of range"),
        battle::AssessRegimentFireDirective(World, Recipient->id) == battle::RegimentFireStatus::OutOfRange);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentOfficerOrderPresentationTest, "RegimentBattle.OfficerOrderPresentation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentManeuverOrderTest, "RegimentBattle.ManeuverOrder",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentWaterlooCuirassierManeuverTest,
    "RegimentBattle.ManeuverOrder.WaterlooCuirassiers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentWaterlooCuirassierManeuverTest::RunTest(const FString&)
{
    const FGuid WaterlooId(0x7E801C0A, 0x1E9941BD, 0x983E0DFE, 0x4DC07B33);
    FMissionPreset Preset;
    if (!TestTrue(TEXT("Load Waterloo"), RegimentMissionPresets::LoadBuiltIn(WaterlooId, Preset)))
        return false;
    const auto Opening = MakeMissionOpening(Preset);
    auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
    Scenario.rules.local_player_signals = true;
    auto Created = battle::CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("Deploy Waterloo"), bool(Created)))
        return false;
    auto& World = Created.value;
    const auto Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
    const auto TryManeuver = [&](battle::World State, battle::RegimentId Cuirassiers, battle::Vec3 Goal)
    {
        const auto* Regiment = battle::FindRegiment(State, Cuirassiers);
        const auto Officer = std::ranges::find(State.officers, battle::Commander(State, Cuirassiers),
            &battle::OfficerSpec::id);
        if (!TestTrue(TEXT("Possess the French cuirassier commander"), Regiment && Officer != State.officers.end() &&
            battle::AcquireControl(State, Officer->unit) == battle::Status::Ok))
            return;
        const auto Start = Regiment->pose;
        const auto Routes = RegimentOfficerOrders::PreviewManeuver(State, Navigation, Cuirassiers, Goal, {}, false);
        const auto March = battle::FindGroundMarchRoute(Navigation, State, *Regiment, Goal, Start.yaw);
        TestTrue(TEXT("The preview follows the same ground route as an active march"),
            Routes.size() == 1 && March.status == battle::Status::Ok && Routes.front().Path == March.waypoints);
        if (!TestTrue(FString::Printf(TEXT("Regiment %llu at tick %llu: plot a maneuver from (%.2f, %.2f) yaw %.2f to the open flank"),
            static_cast<unsigned long long>(Cuirassiers.value), static_cast<unsigned long long>(State.tick),
            Start.position.x, Start.position.y, Start.yaw),
            Routes.size() == 1 && Routes.front().bReachable))
            return;

        std::vector<battle::CommandEnvelope> Pending;
        uint64 Sequence = 1;
        const auto Notice = RegimentOfficerOrders::QueueManeuver(State, Routes, battle::OrderType::MoveTo,
            battle::MovementPace::Walk, Pending, Sequence, Navigation);
        if (!TestEqual(FString::Printf(TEXT("The plotted move is queued. Notice: %s"), *Notice.ToString()),
            Pending.size(), size_t(1)))
            return;
        bool bBlockedCrossing = false;
        bool bBodyCollision = false;
        bool bReachedOnTime = false;
        std::vector<battle::Vec3> RiderPositions;
        RiderPositions.reserve(Regiment->units.size());
        // A wide regiment can reach the point in travel orientation before completing its wheel.
        constexpr int32 TravelTicks = 700, WheelTicks = 700;
        for (int32 Tick = 0; Tick < TravelTicks + WheelTicks; ++Tick)
        {
            if (!battle::Step(State, Pending, {}, Navigation))
            {
                AddError(TEXT("The simulation rejected the plotted maneuver"));
                return;
            }
            Pending.clear();
            // A rider catching up during a wheel may be outside the nominal footprint.
            RiderPositions.clear();
            for (const auto Rider : Regiment->units)
                if (const auto* Unit = battle::FindUnit(State, Rider); Unit && Unit->alive)
                    RiderPositions.push_back(Unit->pose.position);
            for (const auto& Ally : State.regiments)
            {
                if (Ally.id == Cuirassiers || Ally.team != Regiment->team || Ally.units.empty())
                    continue;
                if (battle::RectanglesOverlap(Regiment->pose, battle::Footprint(*Regiment), Ally.pose, battle::Footprint(Ally)))
                    bBlockedCrossing |= !battle::CanPassAlliedFormation(State, *Regiment, Ally);
                const float Separation = Regiment->formation.body_radius_m + Ally.formation.body_radius_m;
                for (const auto Id : Ally.units)
                {
                    const auto* Unit = battle::FindUnit(State, Id);
                    if (!Unit || !Unit->alive)
                        continue;
                    bBodyCollision |= std::ranges::any_of(RiderPositions, [&](const auto& Rider)
                    {
                        return FMath::Abs(Rider.x - Unit->pose.position.x) < Separation &&
                            battle::Distance(Rider, Unit->pose.position) + .001f < Separation;
                    });
                }
            }
            if (Tick < TravelTicks && battle::Distance(Regiment->pose.position, Goal) <= .15f)
            {
                if (!bReachedOnTime)
                    TestTrue(TEXT("The ordered footprint is clear on arrival"),
                        battle::FormationMarchArrivalClear(State, *Regiment, {Goal, Start.yaw}));
                bReachedOnTime = true;
            }
            if (bReachedOnTime && Regiment->order && Regiment->order->status == battle::OrderStatus::Completed)
                break;
        }
        TestTrue(TEXT("The cuirassiers reach the point within the original 700 walking ticks"), bReachedOnTime);
        TestTrue(TEXT("The plotted order completes at the requested facing"),
            Regiment->order && Regiment->order->player_direct && Regiment->order->status == battle::OrderStatus::Completed &&
            FMath::Abs(FMath::UnwindRadians(Regiment->pose.yaw - Start.yaw)) < .01f);
        TestFalse(TEXT("The cuirassiers only cross passable allied formations"), bBlockedCrossing);
        TestFalse(TEXT("Individual allies keep their body clearance"), bBodyCollision);
        TestTrue(TEXT("The final station is free of other formations"),
            battle::FormationMarchArrivalClear(State, *Regiment, Regiment->pose));
        TestTrue(FString::Printf(TEXT("The cuirassiers reach the commanded point. Actual position (%.2f, %.2f)"),
            Regiment->pose.position.x, Regiment->pose.position.y), battle::Distance(Regiment->pose.position, Goal) <= .15f);
    };
    TryManeuver(World, {5}, {-83.f, 171.f, 0.f});
    TryManeuver(World, {17}, {-118.f, 194.f, 0.f});
    for (int32 Tick = 0; Tick < 200; ++Tick)
        if (!battle::Step(World, {}, {}, Navigation))
        {
            AddError(TEXT("Could not advance Waterloo to the tenth second"));
            return false;
        }
    TryManeuver(World, {5}, {-83.f, 171.f, 0.f});
    TryManeuver(std::move(World), {17}, {-118.f, 194.f, 0.f});
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSpecialFormationsTest, "RegimentBattle.SpecialFormations",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSpecialFormationsTest::RunTest(const FString&)
{
    using namespace RegimentOfficerOrders;
    using battle::FormationShape;
    using battle::UnitTroop;
    using Order = ERegimentPlayerOrder;
    const battle::RegimentId Friendly{1};
    const battle::FlatNavigationService Navigation;
    const auto Check = [&](ERegimentPlayerOrder Action, FormationShape Shape, FFormationContext Context,
        UnitTroop Troop, battle::CavalryClass Cavalry = {}, bool bMuskets = false, bool bLinear = false,
        bool bLegionary = false)
    {
        auto Scenario = MakeOfficerOrderWorld().scenario;
        Scenario.rules.linear_infantry = bLinear;
        Scenario.regiments[0].skirmisher_count = 0;
        if (Context.Era == TEXT("magical_medieval"))
        {
            Scenario.regiments[0].siege_testudo = bLegionary;
            Scenario.regiments[0].disallow_testudo = !bLegionary;
        }
        if (Shape == FormationShape::Avalanche)
            Scenario.regiments[0].formation.shape = Shape;
        Scenario.regiments[1].pose.position.x = 70.f;
        auto Unit = Scenario.units.front();
        Unit.troop = Troop;
        Unit.cavalry = Cavalry;
        Unit.ranged_weapon = bMuskets ? battle::RangedWeapon::Musket : battle::RangedWeapon::None;
        Unit.archer = bMuskets;
        Scenario.units[0] = Unit;
        Unit.id = {11};
        Scenario.units[1] = Unit;
        for (uint64 Index = 0; Index < 24; ++Index)
        {
            Unit.id = {100 + Index};
            Scenario.units.push_back(Unit);
        }
        auto World = battle::CreateWorld(Scenario, 42).value;
        auto* Regiment = battle::FindRegiment(World, Friendly);
        if (!TestNotNull(TEXT("Formation fixture creates a regiment"), Regiment) ||
            !TestTrue(TEXT("Formation fixture possesses its commander"), battle::AcquireControl(World, {10}) == battle::Status::Ok))
            return;
        if (Shape == FormationShape::Avalanche &&
            !TestTrue(TEXT("Orcs can use a travel column before deploying"), battle::ReformRegiment(World, Friendly,
                battle::TravelColumnFormation(Regiment->formation)) == battle::Status::Ok))
            return;
        const auto Mask = SpecialFormations(World, *Regiment, Context);
        const bool bAllowed = Shape != FormationShape::Rectangle;
        TestEqual(TEXT("Officer sees this order only where appropriate"),
            (Mask & RegimentSpecialFormationBit(Action)) != 0, bAllowed);
        std::vector<battle::CommandEnvelope> Pending;
        uint64 Sequence = 1;
        QueueOrder(World, Navigation, Friendly, Action, {}, Pending, Sequence, Context);
        if (!TestEqual(TEXT("Only a permitted special formation is sent"), Pending.size(), bAllowed ? size_t(1) : size_t(0)) || !bAllowed)
            return;
        TestTrue(TEXT("Formation uses the existing reform command"), Pending.front().command.kind == battle::CommandKind::ReformRegiment);
        TestTrue(TEXT("Reform carries the actual new geometry"), Pending.front().command.formation.shape == Shape);
        const auto Rectangular = Shape == FormationShape::Avalanche ? Order::Column : Order::Line;
        QueueOrder(World, Navigation, Friendly, Rectangular, {}, Pending, Sequence, Context);
        if (TestEqual(TEXT("A rectangular formation can cancel a queued special formation"), Pending.size(), size_t(2)))
            TestTrue(TEXT("The replacement is rectangular"), Pending.back().command.formation.shape == FormationShape::Rectangle);
        Pending.resize(1);
        if (TestTrue(TEXT("The simulation consumes the officer's formation command"), bool(battle::Step(World, Pending, {}, Navigation))))
            TestTrue(TEXT("The selected special formation stays active when the officer's AI updates"),
                battle::FindRegiment(World, Friendly)->formation.shape == Shape);
    };
    Check(Order::Wedge, FormationShape::Wedge, {TEXT("high_medieval"), TEXT("livonian_order")}, UnitTroop::Mounted, battle::CavalryClass::Heavy);
    Check(Order::Wedge, FormationShape::Rectangle, {TEXT("ancient"), TEXT("carthage")}, UnitTroop::Mounted, battle::CavalryClass::Light);
    Check(Order::Square, FormationShape::Square, {TEXT("napoleonic"), TEXT("france")}, UnitTroop::Infantry, {}, true, true);
    Check(Order::Square, FormationShape::Square, {TEXT("great_northern_war"), TEXT("russia")}, UnitTroop::Infantry, {}, true);
    Check(Order::OpenOrder, FormationShape::OpenOrder, {TEXT("napoleonic"), TEXT("france")}, UnitTroop::Infantry, {}, true, true);
    Check(Order::OpenOrder, FormationShape::OpenOrder, {TEXT("napoleonic"), TEXT("russia")}, UnitTroop::Infantry, {}, true, true);
    Check(Order::OpenOrder, FormationShape::Rectangle, {TEXT("great_northern_war"), TEXT("russia")}, UnitTroop::Infantry, {}, true);
    Check(Order::Testudo, FormationShape::Testudo, {TEXT("ancient"), TEXT("rome")}, UnitTroop::Infantry);
    Check(Order::Testudo, FormationShape::Rectangle, {TEXT("ancient"), TEXT("rome")}, UnitTroop::Spearman);
    Check(Order::Testudo, FormationShape::Testudo, {TEXT("magical_medieval"), TEXT("undead")},
        UnitTroop::Infantry, {}, false, false, true);
    Check(Order::Testudo, FormationShape::Rectangle, {TEXT("magical_medieval"), TEXT("undead")}, UnitTroop::Spearman);
    Check(Order::Avalanche, FormationShape::Avalanche, {TEXT("magical_medieval"), TEXT("orcs")}, UnitTroop::Infantry);
    Check(Order::Avalanche, FormationShape::Rectangle, {TEXT("magical_medieval"), TEXT("undead")}, UnitTroop::Infantry);
    Check(Order::Circle, FormationShape::Circle, {TEXT("high_medieval"), TEXT("rus")}, UnitTroop::Spearman);
    Check(Order::Circle, FormationShape::Rectangle, {TEXT("napoleonic"), TEXT("france")}, UnitTroop::Infantry, {}, true, true);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFrontageOrdersTest, "RegimentBattle.OfficerOrders.Frontage",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFrontageOrdersTest::RunTest(const FString&)
{
    using namespace RegimentOfficerOrders;
    using Order = ERegimentPlayerOrder;
    const battle::RegimentId Friendly{1};
    const battle::UnitId Officer{10};
    const battle::FlatNavigationService Navigation;
    auto Scenario = MakeOfficerOrderWorld().scenario;
    Scenario.rules.linear_infantry = true;
    Scenario.regiments[0].formation.columns = 3;
    Scenario.regiments[0].skirmisher_count = 0;
    for (auto& Regiment : Scenario.regiments)
        if (Regiment.team != 0)
            Regiment.pose.position.x = 100.f;
    for (uint64 Index = 0; Index < 6; ++Index)
    {
        auto Unit = Scenario.units.front();
        Unit.id = {100 + Index};
        Scenario.units.push_back(Unit);
    }
    for (auto& Unit : Scenario.units)
        if (const auto Match = std::ranges::find(Scenario.regiments, Unit.regiment, &battle::RegimentSpec::id);
            Match != Scenario.regiments.end() && Match->team != 0)
            Unit.pose = Match->pose;

    auto World = battle::CreateWorld(Scenario, 42).value;
    if (!TestTrue(TEXT("Fixture possesses its officer"), battle::AcquireControl(World, Officer) == battle::Status::Ok))
        return false;

    std::vector<battle::CommandEnvelope> Pending;
    uint64 Sequence = 1;
    QueueOrder(World, Navigation, {2}, Order::WidenFrontage, {}, Pending, Sequence);
    TestTrue(TEXT("An enemy regiment cannot be reformed"), Pending.empty());
    QueueOrder(World, Navigation, Friendly, Order::WidenFrontage, {}, Pending, Sequence);
    QueueOrder(World, Navigation, Friendly, Order::WidenFrontage, {}, Pending, Sequence);
    QueueOrder(World, Navigation, Friendly, Order::NarrowFrontage, {}, Pending, Sequence);
    if (!TestEqual(TEXT("Each permitted change queues a reform"), Pending.size(), size_t(3)))
        return false;

    auto Expected = Scenario.regiments[0].formation;
    Expected.columns = 4;
    const auto& First = Pending.front().command;
    TestTrue(TEXT("The first reform carries the officer, unit, and preserved formation geometry"),
        First.kind == battle::CommandKind::ReformRegiment && First.unit == Officer &&
        First.regiment == Friendly && First.formation == Expected);
    TestEqual(TEXT("Widening again uses the queued frontage"), Pending[1].command.formation.columns, uint32(5));
    TestTrue(TEXT("Narrowing uses the most recent queued frontage"), Pending.back().command.formation == Expected);
    if (!TestTrue(TEXT("The reform commands execute"), bool(battle::Step(World, Pending, {}, Navigation))))
        return false;
    const auto* Regiment = battle::FindRegiment(World, Friendly);
    if (!TestNotNull(TEXT("The regiment survives the reforms"), Regiment))
        return false;
    TestTrue(TEXT("The resulting frontage survives the infantry AI update"),
        Regiment->formation == Expected && Regiment->manual_frontage);
    TestTrue(TEXT("The reform keeps the regiment center and heading"), Regiment->pose == Scenario.regiments[0].pose);

    Scenario.obstacles.push_back({-1.f, 2.7f, 1.f, 4.f, true});
    World = battle::CreateWorld(Scenario, 42).value;
    if (!TestTrue(TEXT("The obstructed fixture possesses its officer"), battle::AcquireControl(World, Officer) == battle::Status::Ok))
        return false;
    Pending.clear();
    QueueOrder(World, Navigation, Friendly, Order::WidenFrontage, {}, Pending, Sequence);
    TestTrue(TEXT("Widening respects an impassable obstacle beside the current formation"), Pending.empty());
    QueueOrder(World, Navigation, Friendly, Order::NarrowFrontage, {}, Pending, Sequence);
    QueueOrder(World, Navigation, Friendly, Order::NarrowFrontage, {}, Pending, Sequence);
    QueueOrder(World, Navigation, Friendly, Order::NarrowFrontage, {}, Pending, Sequence);
    if (TestEqual(TEXT("Narrowing can fit but stops at one file"), Pending.size(), size_t(2)))
        TestEqual(TEXT("One file is the minimum frontage"), Pending.back().command.formation.columns, uint32(1));
    World.scenario.field_bounds = battle::TerrainFieldBounds{3.f, 120.f};
    Pending.clear();
    QueueOrder(World, Navigation, Friendly, Order::NarrowFrontage, {}, Pending, Sequence);
    TestTrue(TEXT("Narrowing cannot extend the column past the edge of the field"), Pending.empty());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentRearRankOrderTest, "RegimentBattle.OfficerOrders.RearRank",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentRearRankOrderTest::RunTest(const FString&)
{
    auto World = MakeOfficerOrderWorld();
    const battle::FlatNavigationService Navigation;
    const battle::UnitId Captain{10};
    const battle::RegimentId Regiment{1};
    if (!TestTrue(TEXT("Captain can be possessed"), battle::AcquireControl(World, Captain) == battle::Status::Ok))
        return false;
    std::vector<battle::CommandEnvelope> Pending;
    uint64 Sequence = 1;
    const auto Queue = [&](ERegimentPlayerOrder Order)
    {
        RegimentOfficerOrders::QueueOrder(World, Navigation, Regiment, Order, {}, Pending, Sequence);
    };

    Queue(ERegimentPlayerOrder::FollowRearRank);
    if (!TestEqual(TEXT("Rear command is available from the same order queue"), Pending.size(), size_t(1)))
        return false;
    TestTrue(TEXT("Rear command explicitly requests the rear rank"),
        Pending.back().command.kind == battle::CommandKind::SetRegimentFollowing && Pending.back().command.follow_enabled &&
        Pending.back().command.follow_position == battle::RegimentFollowPosition::RearRank);
    TestTrue(TEXT("A queued change highlights the rear-rank mode immediately"), RegimentOfficerOrders::DescribeOrder(
        World, *battle::FindRegiment(World, Regiment), Pending, true).FollowMode == ERegimentFollowMode::OfficerAtRear);

    Queue(ERegimentPlayerOrder::Follow);
    if (!TestEqual(TEXT("Selecting ordinary follow switches the queued mode"), Pending.size(), size_t(2)))
        return false;
    TestTrue(TEXT("Ordinary follow keeps the officers in front"),
        Pending.back().command.follow_enabled &&
        Pending.back().command.follow_position == battle::RegimentFollowPosition::BehindOfficer);
    Queue(ERegimentPlayerOrder::Follow);
    if (!TestEqual(TEXT("Repeating the current mode queues its stop"), Pending.size(), size_t(3)))
        return false;
    TestFalse(TEXT("The stop packet disables following"), Pending.back().command.follow_enabled);

    Pending.clear();
    Queue(ERegimentPlayerOrder::Follow);
    if (!TestEqual(TEXT("Front command queues at the first row"), Pending.size(), size_t(1)))
        return false;
    const auto Started = battle::Step(World, Pending, {}, Navigation);
    if (!TestTrue(TEXT("Front command is applied"), bool(Started)))
        return false;
    const auto* Led = battle::FindRegiment(World, Regiment);
    TestTrue(TEXT("The near officer occupies the first row"), Led->follow_position == battle::RegimentFollowPosition::FrontRank);
    Pending.clear();
    Queue(ERegimentPlayerOrder::Follow);
    if (!TestEqual(TEXT("F from an occupied front rank queues one command"), Pending.size(), size_t(1)))
        return false;
    TestFalse(TEXT("F releases an occupied front rank"), Pending.back().command.follow_enabled);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPendingOfficerPreviewTest, "RegimentBattle.PendingOfficerPreview",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPendingOfficerPreviewTest::RunTest(const FString&)
{
    auto World = MakeOfficerOrderWorld();
    using battle::CommandKind;
    const battle::UnitId First{10};
    const battle::UnitId Second{20};
    battle::Command Command;
    Command.kind = CommandKind::AcquireControl;
    Command.unit = First;
    std::vector<battle::CommandEnvelope> Pending{{World.tick, 1, Command}};
    TestTrue(TEXT("A queued selection is visible before any simulation step"),
        RegimentOfficerOrders::PendingOfficer(World, Pending) == First && !World.controlled);

    Command.unit = Second;
    Pending.push_back({World.tick, 2, Command});
    TestTrue(TEXT("The newer choice replaces the previous portrait"),
        RegimentOfficerOrders::PendingOfficer(World, Pending) == Second);
    auto* Candidate = battle::FindUnit(World, Second);
    if (!TestNotNull(TEXT("The second officer exists"), Candidate))
        return false;
    Candidate->alive = false;
    TestFalse(TEXT("A fallen officer cannot leave a pending portrait"),
        bool(RegimentOfficerOrders::PendingOfficer(World, Pending)));
    Candidate->alive = true;
    Pending.pop_back();

    const battle::FlatNavigationService Navigation;
    if (!TestTrue(TEXT("The queued possession is applied on resume"), bool(battle::Step(World, Pending, {}, Navigation))))
        return false;
    TestTrue(TEXT("The actual officer replaces the preview once acquired"),
        World.controlled == First && !RegimentOfficerOrders::PendingOfficer(World, Pending));
    Pending.clear();
    Command.kind = CommandKind::ReleaseControl;
    Command.unit = First;
    Pending.push_back({World.tick, 3, Command});
    TestFalse(TEXT("Leaving an officer never presents a pending portrait"),
        bool(RegimentOfficerOrders::PendingOfficer(World, Pending)));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentRedoubtManeuverTest, "RegimentBattle.ManeuverOrder.RedoubtStation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentRedoubtManeuverTest::RunTest(const FString&)
{
    auto World = MakeOfficerOrderWorld();
    if (!TestTrue(TEXT("Officer takes command"), battle::AcquireControl(World, {10}) == battle::Status::Ok))
        return false;
    World.scenario.obstacles.push_back({-24.f, -8.f, -10.f, 8.f, false, battle::TerrainFeature::RedoubtInterior});
    const battle::FlatNavigationService Navigation;
    const battle::Vec3 Cursor{-16.f, 1.25f, 0.f};
    auto Routes = RegimentOfficerOrders::PreviewManeuver(World, Navigation, {1}, Cursor, {}, false);
    if (!TestTrue(TEXT("The move preview reaches a station"), Routes.size() == 1 && Routes[0].bReachable))
        return false;
    const auto& Route = Routes[0];
    TestTrue(TEXT("The preview snaps to the station"), battle::Distance(Route.Goal.position, Cursor) > .01f);
    TestTrue(TEXT("The route ends on the displayed station"), !Route.Path.empty() &&
        battle::Distance(Route.Path.back().position, Route.Goal.position) < .001f);
    std::vector<battle::CommandEnvelope> Pending;
    uint64 Sequence = 1;
    RegimentOfficerOrders::QueueManeuver(World, Routes, battle::OrderType::MoveTo, battle::MovementPace::Run,
        Pending, Sequence, Navigation);
    TestTrue(TEXT("The officer sends the previewed destination"), Pending.size() == 1 &&
        Pending.front().command.order.point == Route.Goal.position);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFortressManeuverTest, "RegimentBattle.ManeuverOrder.FortressGate",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFortressManeuverTest::RunTest(const FString&)
{
    using namespace RegimentOfficerOrders;
    auto Scenario = MakeOfficerOrderWorld().scenario;
    battle::MarchFortress Fort{{10.f, 0.f, 0.f}, 10.f, 12.f, .8f, 4.8f};
    Fort.defending_team = 1;
    Scenario.fortress = Fort;
    Scenario.siege_segments = battle::MarchFortressSegments(Fort);
    for (const auto& Segment : Scenario.siege_segments)
        Scenario.obstacles.push_back(Segment.bounds);
    const auto Piers = battle::MarchFortressGatePiers(Fort);
    Scenario.obstacles.insert(Scenario.obstacles.end(), Piers.begin(), Piers.end());
    for (const auto Position : battle::MarchFortressTowers(Fort))
    {
        const float HalfWidth = battle::MarchFortressTowerHalfWidth(Fort);
        Scenario.obstacles.push_back({Position.x - HalfWidth, Position.y - HalfWidth,
            Position.x + HalfWidth, Position.y + HalfWidth, false, battle::TerrainFeature::Barrier});
    }
    for (auto& Regiment : Scenario.regiments)
    {
        if (Regiment.id.value == 2)
            Regiment.pose.position = {30.f, 24.f, 0.f};
        else
        {
            Regiment.team = 0;
            Regiment.formation.spacing_m = 4.f;
            Regiment.pose.position = {-18.f, Regiment.id.value == 1 ? -5.f : 5.f, 0.f};
        }
        for (auto& Unit : Scenario.units)
            if (Unit.regiment == Regiment.id)
                Unit.pose = Regiment.pose;
    }
    auto Created = battle::CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("The fortress maneuver fixture is valid"), bool(Created)))
        return false;
    auto& World = Created.value;
    const battle::FlatNavigationService Navigation;
    if (!TestTrue(TEXT("The first officer takes command"), battle::AcquireControl(World, {10}) == battle::Status::Ok))
        return false;

    const battle::Vec3 FirstGoal{11.f, -5.f, 0.f};
    const auto Closed = PreviewManeuver(World, Navigation, {1}, FirstGoal, {}, false, false, {}, true);
    TestTrue(TEXT("An intact gate blocks the move"), Closed.size() == 1 && !Closed.front().bReachable);
    if (!TestTrue(TEXT("The defending gate opens"),
        battle::DamageSiegeSegment(World, battle::FortressGateSegment(World), {10}, battle::SiegeGateHits)))
        return false;

    const auto First = PreviewManeuver(World, Navigation, {1}, FirstGoal, {}, false, false, {}, true);
    if (!TestTrue(TEXT("The formed regiment can plot a move through the open gate"),
        First.size() == 1 && First.front().bReachable && First.front().Path.size() > 1))
        return false;
    TestTrue(TEXT("The preview keeps the chosen destination and frontage"),
        First.front().Path.back().position == FirstGoal && !First.front().Columns);
    std::vector<battle::CommandEnvelope> Pending;
    uint64 Sequence = 1;
    QueueManeuver(World, First, battle::OrderType::MoveTo, battle::MovementPace::Walk,
        Pending, Sequence, Navigation);
    if (!TestTrue(TEXT("The officer sends the move through the gate"), Pending.size() == 1 &&
        Pending.front().command.order.point == FirstGoal && !Pending.front().command.order.move_columns))
        return false;

    if (!TestTrue(TEXT("The second officer takes command"), battle::AcquireControl(World, {30}) == battle::Status::Ok))
        return false;
    {
        auto Yard = World;
        battle::FindRegiment(Yard, {3})->pose.position = {6.f, -5.f, 0.f};
        const battle::Vec3 YardGoal{16.f, -5.f, 0.f};
        auto Crossing = PreviewManeuver(Yard, Navigation, {3}, YardGoal, {}, false, false, Pending, true);
        if (!TestTrue(TEXT("The second regiment can march across the courtyard"),
            Crossing.size() == 1 && Crossing.front().bReachable))
            return false;
        CheckManeuverConflicts(Yard, Navigation, Crossing, battle::OrderType::MoveTo,
            battle::MovementPace::Walk, Pending);
        TestTrue(TEXT("A courtyard march cannot cross the reserved arrival footprint"),
            !Crossing.front().bReachable && Crossing.front().TrafficConflict &&
            Crossing.front().TrafficConflict->Other == battle::RegimentId{1});
    }
    auto Occupied = PreviewManeuver(World, Navigation, {3}, FirstGoal, {}, false, false, Pending, true);
    QueueManeuver(World, Occupied, battle::OrderType::MoveTo, battle::MovementPace::Walk,
        Pending, Sequence, Navigation);
    TestEqual(TEXT("An already reserved destination remains blocked"), Pending.size(), size_t(1));
    const battle::Vec3 SecondGoal{11.f, 5.f, 0.f};
    auto Distinct = PreviewManeuver(World, Navigation, {3}, SecondGoal, {}, false, false, Pending, true);
    QueueManeuver(World, Distinct, battle::OrderType::MoveTo, battle::MovementPace::Walk,
        Pending, Sequence, Navigation);
    TestTrue(TEXT("A second regiment can reserve a distinct destination via the same gate"),
        Pending.size() == 2 && Pending.back().command.order.point == SecondGoal);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentManeuverPassageTest, "RegimentBattle.ManeuverPreview.AlliedPassage",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentManeuverPassageTest::RunTest(const FString&)
{
    auto Scenario = MakeOfficerOrderWorld().scenario;
    Scenario.regiments[1].team = 0;
    auto World = battle::CreateWorld(Scenario, 42).value;
    if (!TestTrue(TEXT("Acquire the marching officer"), battle::AcquireControl(World, {10}) == battle::Status::Ok))
        return false;
    const battle::FlatNavigationService Navigation;
    const auto Plot = [&](float X)
    {
        const auto Routes = RegimentOfficerOrders::PreviewManeuver(World, Navigation, {1}, {X, 0.f, 0.f}, {}, false);
        return Routes.size() == 1 && Routes[0].bReachable;
    };
    TestTrue(TEXT("A march may pass through an eligible ally"), Plot(18.f));
    TestFalse(TEXT("The ally still holds its own station"), Plot(9.f));
    battle::FindRegiment(World, {2})->melee_engaged = true;
    TestFalse(TEXT("An ally engaged in melee blocks the same direct route"), Plot(18.f));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAvalancheColumnTest, "RegimentBattle.ManeuverPreview.AvalancheColumn",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAvalancheColumnTest::RunTest(const FString&)
{
    using namespace RegimentOfficerOrders;
    auto Scenario = MakeOfficerOrderWorld().scenario;
    auto& Spec = Scenario.regiments[0];
    Spec.formation.shape = battle::FormationShape::Avalanche;
    Spec.skirmisher_count = 0;
    const auto Column = battle::TravelColumnFormation(Spec.formation);
    auto World = battle::CreateWorld(Scenario, 42).value;
    if (!TestTrue(TEXT("Acquire the avalanche commander"), battle::AcquireControl(World, {10}) == battle::Status::Ok))
        return false;
    const battle::FlatNavigationService Navigation;
    std::vector<battle::CommandEnvelope> Commands;
    uint64 Sequence = 1;
    QueueOrder(World, Navigation, Spec.id, ERegimentPlayerOrder::Column, {}, Commands, Sequence,
        {TEXT("magical_medieval"), TEXT("orcs")});
    const auto* Regiment = battle::FindRegiment(World, Spec.id);
    if (!TestTrue(TEXT("Column switches the avalanche to its authored travel geometry"),
        Commands.size() == 1 && battle::Step(World, Commands, {}, Navigation) && Regiment->formation == Column))
        return false;
    Commands.clear();
    const battle::Vec3 Anchor{6.f, -10.3f, 0.f};
    const auto Plot = PreviewManeuver(World, Navigation, Spec.id, Anchor, Anchor + battle::Vec3{0.f, 50.f, 0.f}, false);
    if (!TestTrue(TEXT("Travel in column remains reachable"), Plot.size() == 1 && Plot.front().bReachable))
        return false;
    const auto& Route = Plot.front();
    const float Width = battle::Footprint(*Regiment).width_m;
    TestTrue(TEXT("Overdrag stops at the travel column limit and keeps the first edge"),
        Route.Columns == Column.columns && FMath::IsNearlyEqual(Route.Goal.position.y, Anchor.y + .5f * Width) &&
        FMath::IsNearlyEqual(ManeuverArrivalFootprint(*Regiment, Route).width_m, Width));
    QueueManeuver(World, Plot, battle::OrderType::MoveTo, battle::MovementPace::March, Commands, Sequence, Navigation);
    if (!TestEqual(TEXT("The column receives the plotted move"), Commands.size(), size_t(1)))
        return false;
    for (int32 Tick = 0; Tick < 360; ++Tick)
    {
        if (!battle::Step(World, Commands, {}, Navigation))
            return false;
        Commands.clear();
        if (Regiment->order && Regiment->order->status == battle::OrderStatus::Completed)
            break;
    }
    TestTrue(TEXT("The overdragged move completes without an illegal reform"),
        Regiment->order && Regiment->order->status == battle::OrderStatus::Completed &&
        battle::Distance(Regiment->pose.position, Route.Goal.position) < .02f && Regiment->formation == Column);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentManeuverAnchorTest, "RegimentBattle.ManeuverPreview.AnchoredWidth",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentManeuverAnchorTest::RunTest(const FString&)
{
    using namespace RegimentOfficerOrders;
    auto World = MakeOfficerOrderWorld();
    if (battle::AcquireControl(World, {10}) != battle::Status::Ok)
        return false;
    const battle::FlatNavigationService Navigation;
    const battle::Vec3 Anchor{6.f, -11.3f, 0.f};
    const auto Plot = [&](float Amount)
    {
        return PreviewManeuver(World, Navigation, {1}, Anchor, Anchor + battle::Vec3{0.f, Amount, 0.f}, false);
    };
    auto* Blocker = battle::FindRegiment(World, {2});
    const auto AtEnemy = [&] { return PreviewManeuver(World, Navigation, {1}, Blocker->pose.position, {}, false); };
    const auto Blocked = AtEnemy();
    Blocker->panic = true;
    const auto Open = AtEnemy();
    Blocker->panic = false;
    TestTrue(TEXT("Only routed troops release the occupied front"),
        Blocked.size() == 1 && !Blocked[0].bReachable && Open.size() == 1 && Open[0].bReachable);
    const auto Click = Plot(.4f), Exact = Plot(2.6f), Long = Plot(50.f), Reversed = Plot(-50.f);
    if (!TestTrue(TEXT("All gestures produce a preview"), Click.size() == 1 && Exact.size() == 1 &&
        Long.size() == 1 && Reversed.size() == 1))
        return false;
    TestTrue(TEXT("A short click retains the point and current formation"),
        !Click[0].Columns && Click[0].Goal.position == Anchor);
    TestTrue(TEXT("Two files at 2 m spacing plus two 30 cm radii reach full width"),
        Exact[0].Columns == 2 && FMath::IsNearlyEqual(Exact[0].Goal.position.y, -10.f));
    TestTrue(TEXT("The grabbed end stays fixed beyond the last file in both directions"),
        Long[0].Columns == 2 && FMath::IsNearlyEqual(Long[0].Goal.position.y, -10.f) &&
        FMath::IsNearlyEqual(Reversed[0].Goal.position.y, -12.6f) &&
        FMath::IsNearlyZero(Long[0].Goal.yaw) && FMath::IsNearlyZero(Reversed[0].Goal.yaw));

    std::vector<battle::CommandEnvelope> Commands;
    uint64 Sequence = 1;
    QueueManeuver(World, Long, battle::OrderType::MoveTo, battle::MovementPace::March, Commands, Sequence, Navigation);
    if (!TestTrue(TEXT("The plotted goal is delivered"), Commands.size() == 1))
        return false;
    const auto* Regiment = battle::FindRegiment(World, {1});
    for (int32 Tick = 0; Tick < 360; ++Tick)
    {
        if (!battle::Step(World, Commands, {}, Navigation))
            return false;
        Commands.clear();
        if (Regiment->order && Regiment->order->status == battle::OrderStatus::Completed)
            break;
    }
    TestTrue(TEXT("The active march reaches the previewed front at full width"),
        battle::Distance(Regiment->pose.position, {6.f, -10.f, 0.f}) < .02f && Regiment->formation.columns == 2);
    return !HasAnyErrors();
}

bool FRegimentManeuverOrderTest::RunTest(const FString&)
{
    using namespace RegimentOfficerOrders;
    auto World = MakeOfficerOrderWorld();
    TestTrue(TEXT("Fixture possesses the regiment officer"), battle::AcquireControl(World, {10}) == battle::Status::Ok);
    const battle::FlatNavigationService Navigation;
    auto Plan = PreviewManeuver(World, Navigation, {1}, {6, -11.3f, 0}, battle::Vec3{6, -8.7f, 0}, false);
    if (!TestEqual(TEXT("The officer previews exactly his regiment"), Plan.size(), size_t(1)))
        return false;
    TestTrue(TEXT("The dragged front is centered between the two ends"),
        battle::Distance(Plan.front().Goal.position, {6, -10, 0}) < .001f);
    TestEqual(TEXT("The formation faces beyond the front and toward the maneuver"),
        Plan.front().Goal.yaw, 0.f, .001f);
    TestTrue(TEXT("The drag determines a legal width"), Plan.front().Columns == 2);

    std::vector<battle::CommandEnvelope> Pending;
    uint64 Sequence = 3;
    const bool Reachable = Plan.front().bReachable;
    TestTrue(TEXT("The preview finds a valid route"), Reachable);
    Plan.front().bReachable = false;
    QueueManeuver(World, Plan, battle::OrderType::MoveTo, battle::MovementPace::Run, Pending, Sequence, Navigation);
    TestTrue(TEXT("An obstructed route queues no commands"), Pending.empty() && Sequence == 3);
    Plan.front().bReachable = Reachable;
    QueueManeuver(World, Plan, battle::OrderType::MoveTo, battle::MovementPace::Run, Pending, Sequence, Navigation);
    if (!TestEqual(TEXT("A valid maneuver queues one delivered order"), Pending.size(), size_t(1)))
        return false;
    const auto& Direct = Pending.front().command.order;
    TestTrue(TEXT("Pace, facing and width survive the command boundary"),
        Direct.pace == battle::MovementPace::Run && Direct.facing == Plan.front().Goal.yaw &&
        Direct.move_columns == Plan.front().Columns && Direct.delivery_tick > World.tick);

    battle::FindRegiment(World, {1})->formation.columns = 1;
    World.scenario.obstacles.push_back({5.8f, -11.4f, 6.2f, -10.8f, true});
    const auto Narrow = PreviewManeuver(World, Navigation, {1}, {6, -10, 0}, {}, false);
    const auto Wide = PreviewManeuver(World, Navigation, {1}, {6, -11.3f, 0}, battle::Vec3{6, -8.7f, 0}, false);
    TestTrue(TEXT("The column itself can reach the destination"), Narrow.size() == 1 && Narrow.front().bReachable);
    TestTrue(TEXT("The preview rejects a frontage that would overlap the wall"), Wide.size() == 1 && !Wide.front().bReachable);
    return !HasAnyErrors();
}

bool FRegimentOfficerOrderPresentationTest::RunTest(const FString&)
{
    using namespace RegimentOfficerOrders;
    auto World = MakeOfficerOrderWorld();
    if (!TestTrue(TEXT("Officer is possessed"), battle::AcquireControl(World, {10}) == battle::Status::Ok))
        return false;

    const battle::FlatNavigationService Navigation;
    auto& Regiment = *battle::FindRegiment(World, {1});
    std::vector<battle::CommandEnvelope> Pending;
    uint64 Sequence = 1;
    QueueOrder(World, Navigation, Regiment.id, ERegimentPlayerOrder::Follow, {}, Pending, Sequence);
    const auto QueuedFollow = DescribeOrder(World, Regiment, Pending, true);
    TestTrue(TEXT("Order awaits simulation resume"),
        QueuedFollow.Delivery == ERegimentOrderDelivery::Paused);
    TestTrue(TEXT("Queued order identifies the action and regiment"),
        !QueuedFollow.Action.IsEmpty() && QueuedFollow.Recipient.EqualTo(FText::FromString(TEXT("Полк 1"))));
    TestTrue(TEXT("Order belongs to the selected regiment"),
        DescribeOrder(World, *battle::FindRegiment(World, {2}), Pending, true).Delivery ==
            ERegimentOrderDelivery::None);
    if (!TestTrue(TEXT("BattleCore consumes the follow command"), bool(battle::Step(World, Pending, {}, Navigation))))
        return false;
    Pending.clear();
    const auto Following = DescribeOrder(World, Regiment, Pending, false);
    TestTrue(TEXT("Follow becomes active after the tick"), Following.Follow == ERegimentFollowStatus::Active);
    TestTrue(TEXT("Resuming clears the queued indicator"), Following.Delivery == ERegimentOrderDelivery::None);
    Regiment.melee_engaged = true;
    TestTrue(TEXT("Contact has its own suspended follow status"),
        DescribeOrder(World, Regiment, Pending, false).Follow == ERegimentFollowStatus::Melee);
    Regiment.melee_engaged = false;

    QueueOrder(World, Navigation, Regiment.id, ERegimentPlayerOrder::Hold, {}, Pending, Sequence);
    TestTrue(TEXT("An unprocessed order is queued"),
        DescribeOrder(World, Regiment, Pending, false).Delivery == ERegimentOrderDelivery::Queued);
    if (!TestTrue(TEXT("BattleCore accepts the hold order"), bool(battle::Step(World, Pending, {}, Navigation))))
        return false;
    Pending.clear();
    TestTrue(TEXT("Accepted order is still in transit"),
        DescribeOrder(World, Regiment, Pending, false).Delivery == ERegimentOrderDelivery::InTransit);
    TestTrue(TEXT("Pausing also stops an order in transit"),
        DescribeOrder(World, Regiment, Pending, true).Delivery == ERegimentOrderDelivery::Paused);
    for (int32 Step = 0; !World.pending_orders.empty() && Step <= 25; ++Step)
        if (!TestTrue(TEXT("BattleCore advances toward delivery"), bool(battle::Step(World, {}, {}, Navigation))))
            return false;
    const auto Holding = DescribeOrder(World, Regiment, Pending, false);
    TestTrue(TEXT("Delivered order is distinguished from no player order"),
        Holding.Delivery == ERegimentOrderDelivery::Executing);
    TestTrue(TEXT("The status carries the actual runtime order ID"),
        Regiment.order && Holding.OrderId == Regiment.order->id.value && Holding.OrderId != 0);
    TestTrue(TEXT("The recipient stays the same after delivery"), Holding.Recipient.EqualTo(QueuedFollow.Recipient));
    TestTrue(TEXT("Activity is reported from the live regiment"), !Holding.Activity.IsEmpty());
    if (!TestTrue(TEXT("The delivered order remains available"), Regiment.order.has_value()))
        return false;
    Regiment.deployment_ticks = World.tick + 1;
    const auto Deploying = DescribeOrder(World, Regiment, Pending, false);
    TestTrue(TEXT("An active order waits while the regiment deploys"),
        Deploying.Delivery == ERegimentOrderDelivery::Blocked && !Deploying.OrderDetail.IsEmpty());
    Regiment.deployment_ticks = 0;
    TestTrue(TEXT("The order resumes when the blocker clears"),
        DescribeOrder(World, Regiment, Pending, false).Delivery == ERegimentOrderDelivery::Executing);
    Regiment.order->type = battle::OrderType::MoveTo;
    Regiment.march_lane.emplace();
    Regiment.march_lane->order = Regiment.order->id;
    Regiment.march_lane->stalled_seconds = battle::MarchLane::StallSeconds;
    const auto WaitingForPassage = DescribeOrder(World, Regiment, Pending, false);
    TestTrue(TEXT("Ongoing movement reports a documented route stall"),
        WaitingForPassage.Delivery == ERegimentOrderDelivery::Blocked && !WaitingForPassage.OrderDetail.IsEmpty());
    const auto Controlled = World.controlled;
    World.controlled = {};
    const auto Overview = DescribeOrder(World, Regiment, {}, false);
    TestTrue(TEXT("The map overview still reports the current regiment's blocked order"),
        Overview.Delivery == ERegimentOrderDelivery::Blocked && Overview.OrderId == Regiment.order->id.value &&
        Overview.OrderDetail.EqualTo(WaitingForPassage.OrderDetail));
    World.controlled = Controlled;
    Regiment.march_lane->order = {};
    TestTrue(TEXT("A previous order's stalled lane does not affect a new order"),
        DescribeOrder(World, Regiment, Pending, false).Delivery == ERegimentOrderDelivery::Executing);
    Regiment.march_lane.reset();
    Regiment.order->status = battle::OrderStatus::Completed;
    TestTrue(TEXT("A completed order has its own status"),
        DescribeOrder(World, Regiment, Pending, false).Delivery == ERegimentOrderDelivery::Complete);
    Regiment.order->status = battle::OrderStatus::Failed;
    TestTrue(TEXT("A failed application is distinguished from completion"),
        DescribeOrder(World, Regiment, Pending, false).Delivery == ERegimentOrderDelivery::Unapplied);

    FPlayerOrderJournal Journal;
    auto Expiring = *Regiment.order;
    Expiring.id = {};
    Expiring.created_tick = World.tick;
    Expiring.delivery_tick = World.tick + 4;
    Expiring.expiry_tick = World.tick + 3;
    const auto ExpiringId = World.next_order_id;
    if (!TestTrue(TEXT("The simulation accepts an order in transit"), battle::SubmitOrder(World, Expiring) == battle::Status::Ok))
        return false;
    Journal.Observe(World);
    for (int32 Step = 0; Step < 5; ++Step)
        if (!TestTrue(TEXT("Simulation advances past expiry"), bool(battle::Step(World, {}, {}, Navigation))))
            return false;
    Journal.Observe(World);
    const auto Lost = DescribeOrder(World, Regiment, Pending, false, &Journal);
    TestTrue(TEXT("Expired in-transit command is reported using its own ID"),
        Lost.Delivery == ERegimentOrderDelivery::Unapplied && Lost.OrderId == ExpiringId);
    TestTrue(TEXT("An expired order includes the reason"), Lost.OrderDetail.ToString().Contains(TEXT("срок")));
    return !HasAnyErrors();
}

bool FRegimentOfficerOrdersTest::RunTest(const FString& Parameters)
{
    using namespace RegimentOfficerOrders;
    auto World = MakeOfficerOrderWorld();
    const battle::RegimentId Friendly{1}, HiddenEnemy{2};
    auto* Regiment = battle::FindRegiment(World, Friendly);
    if (!TestNotNull(TEXT("The fixture has a friendly regiment"), Regiment))
        return false;
    TestEqual(TEXT("Default selection finds the friendly regiment officer"),
        FindOfficer(World, 0).value, uint64(10));
    TestEqual(TEXT("Only the officer's own living regiment is selectable"), Regiments(World, {10}).size(), size_t(1));
    TestTrue(TEXT("The enemy officer has no player regiment selection"), Regiments(World, {20}).empty());
    if (const auto* Officer = battle::FindUnit(World, {10}))
    {
        TestTrue(TEXT("The hint detects a valid enemy ahead"), SeesEnemyAhead(World, *Officer, {1.f, 0.f, 0.f}));
        TestFalse(TEXT("The hint ignores enemies behind the camera"), SeesEnemyAhead(World, *Officer, {-1.f, 0.f, 0.f}));
        World.smoke.push_back({{4.f, 0.f, 0.f}, 3.f, 10});
        TestFalse(TEXT("The hint shares command visibility through smoke"), SeesEnemyAhead(World, *Officer, {1.f, 0.f, 0.f}));
        World.smoke.clear();
    }

    const battle::FlatNavigationService Navigation;
    std::vector<battle::CommandEnvelope> Pending;
    uint64 Sequence = 4;
    QueueOrder(World, Navigation, Friendly, ERegimentPlayerOrder::Hold, {}, Pending, Sequence);
    TestTrue(TEXT("Unpossessed commands leave the queue untouched"), Pending.empty() && Sequence == 4);
    TestTrue(TEXT("Fixture acquires the officer"), battle::AcquireControl(World, {10}) == battle::Status::Ok);
    QueueOrder(World, Navigation, HiddenEnemy, ERegimentPlayerOrder::Hold, {}, Pending, Sequence);
    TestTrue(TEXT("Enemy orders leave the queue untouched"), Pending.empty() && Sequence == 4);

    QueueOrder(World, Navigation, Friendly, ERegimentPlayerOrder::Follow, {}, Pending, Sequence);
    QueueOrder(World, Navigation, Friendly, ERegimentPlayerOrder::Hold, {}, Pending, Sequence);
    if (TestEqual(TEXT("Hold disables queued follow before delivering the order"), Pending.size(), size_t(3)))
    {
        TestTrue(TEXT("Follow toggle binds to the actual officer"), Pending[0].command.follow_enabled &&
            Pending[0].command.unit == battle::UnitId{10});
        TestTrue(TEXT("Manual order submits follow cancellation first"),
            Pending[1].command.kind == battle::CommandKind::SetRegimentFollowing && !Pending[1].command.follow_enabled);
        const auto& Packet = Pending[2];
        TestTrue(TEXT("Hold uses the controlled officer, current tick and high order priority"),
            Packet.command.kind == battle::CommandKind::IssueOrder && Packet.command.order.type == battle::OrderType::Hold &&
            Packet.command.order.issuer == battle::OfficerId{1} && Packet.command.order.priority >= 120 &&
            Packet.tick == World.tick && Packet.sequence == 6);
        auto Recipients = World;
        TestTrue(TEXT("BattleCore consumes the follow and hold packets"), bool(battle::Step(Recipients, Pending, {}, Navigation)));
        TestFalse(TEXT("Follow stays off as the hold order is delivered"),
            bool(battle::FindRegiment(Recipients, Friendly)->following_officer));
        TestEqual(TEXT("One hold order remains in delivery"), Recipients.pending_orders.size(), size_t(1));
    }

    Pending.clear();
    World.scenario.obstacles.push_back({3.f, -2.f, 4.f, 2.f, true});
    QueueOrder(World, Navigation, Friendly, ERegimentPlayerOrder::Attack, battle::Vec3{9.f, 0.f, 0.f}, Pending, Sequence);
    TestTrue(TEXT("Clicking a hidden enemy never redirects fire to a visible enemy"), Pending.empty());
    TestTrue(TEXT("An empty click does not select the nearest regiment"),
        !PointedEnemy(World, {35.f, 35.f, 0.f}));
    const auto Visible = PointedEnemy(World, {20.f, 24.f, 0.f});
    TestEqual(TEXT("The visible regiment is a separate target"), Visible.value, uint64(3));
    const FVector Eye(0, 0, 1.65);
    const auto Body = battle::FindUnit(World, {30})->pose.position;
    const FVector Torso(Body.x, Body.y, Body.z + 1.25);
    const FVector Ray = (Torso - Eye).GetSafeNormal();
    const FVector DistantGround = Eye - Ray * (Eye.Z / Ray.Z);
    TestTrue(TEXT("The torso ray's ground point misses the enemy formation"),
        !PointedEnemy(World, {float(DistantGround.X), float(DistantGround.Y), 0.f}));
    const auto TorsoPick = PointedEnemyRay(World, Eye, Ray, DistantGround);
    TestTrue(TEXT("Clicking a visible torso selects its regiment before the distant ground hit"),
        TorsoPick && TorsoPick->Regiment == Visible);
    TestFalse(TEXT("Clicking empty sky leaves target selection unconfirmed"),
        PointedEnemyRay(World, Eye, FVector(1, 0, 1).GetSafeNormal(), {}).has_value());
    TestFalse(TEXT("A low ray cannot pick an enemy beyond a sight-blocking obstacle"),
        PointedEnemyRay(World, Eye, FVector(1, 0, -.03).GetSafeNormal(), {}).has_value());
    QueueOrder(World, Navigation, Friendly, ERegimentPlayerOrder::Attack,
        TorsoPick ? std::optional{TorsoPick->Point} : std::nullopt, Pending, Sequence, {},
        TorsoPick ? TorsoPick->Regiment : battle::RegimentId{}, false, TorsoPick ? TorsoPick->Unit : battle::UnitId{});
    if (TestEqual(TEXT("Stationary fire issues one BattleCore directive"), Pending.size(), size_t(1)))
    {
        const auto& Packet = Pending[0].command;
        TestTrue(TEXT("Stationary fire designates the exact enemy"),
            Packet.kind == battle::CommandKind::SetRegimentFireDirective &&
            Packet.fire_directive.mode == battle::RegimentFireMode::TargetRegiment &&
            Packet.fire_directive.target == Visible);
        auto Firing = World;
        const auto Start = battle::FindRegiment(Firing, Friendly)->pose;
        bool bKeepsPost = true;
        bool bKeepsTarget = true;
        for (int32 Tick = 0; Tick < 60; ++Tick)
        {
            if (!TestTrue(TEXT("BattleCore advances the designated fire order"),
                bool(battle::Step(Firing, Pending, {}, Navigation))))
                return false;
            Pending.clear();
            const auto* Holding = battle::FindRegiment(Firing, Friendly);
            bKeepsPost &= Holding && Holding->pose.position == Start.position &&
                std::ranges::all_of(Holding->route, [&](const auto& Waypoint) { return Waypoint.position == Start.position; });
            bKeepsTarget &= Holding && Holding->fire_directive.target == Visible;
        }
        TestTrue(TEXT("The firing regiment stays on its post throughout the pivot"), bKeepsPost);
        TestTrue(TEXT("The regiment keeps the same target throughout the pivot"), bKeepsTarget);
        const auto* Holding = battle::FindRegiment(Firing, Friendly);
        TestTrue(TEXT("The regiment turns toward the designated enemy"), Holding && Holding->pose.yaw > Start.yaw + .5f);
        QueueOrder(Firing, Navigation, Friendly, ERegimentPlayerOrder::CeaseFire, {}, Pending, Sequence);
        if (TestEqual(TEXT("Cease-fire issues one independent directive"), Pending.size(), size_t(1)))
        {
            TestTrue(TEXT("BattleCore consumes cease-fire"),
                bool(battle::Step(Firing, Pending, {}, Navigation)));
            const auto* Ceased = battle::FindRegiment(Firing, Friendly);
            TestTrue(TEXT("Cease-fire keeps the designated contact"),
                Ceased && Ceased->fire_discipline == battle::FireDiscipline::Cease &&
                Ceased->fire_directive.target == Visible);
        }
    }

    Pending.clear();
    auto* Screen = battle::FindUnit(World, {31});
    Screen->archer = true;
    Screen->skirmisher = true;
    Screen->pose.position = {22.f, 34.f, 0.f};
    TestTrue(TEXT("The parent formation click does not select a distant detached screen"),
        !PointedEnemy(World, {20.f, 24.f, 0.f}, false, true));
    TestEqual(TEXT("Pointing at a detached file selects its owning regiment"),
        PointedEnemy(World, Screen->pose.position, false, true).value, Visible.value);
    QueueOrder(World, Navigation, Friendly, ERegimentPlayerOrder::Attack, Screen->pose.position,
        Pending, Sequence, {}, Visible, true);
    TestTrue(TEXT("The screen command cannot become a regular formation designation"),
        Pending.size() == 1 && Pending[0].command.kind == battle::CommandKind::SetRegimentFireDirective &&
        Pending[0].command.fire_directive.mode == battle::RegimentFireMode::TargetScreen);
    Screen->skirmisher = false;

    Pending.clear();
    Regiment->panic = true;
    QueueOrder(World, Navigation, Friendly, ERegimentPlayerOrder::Withdraw, {}, Pending, Sequence);
    if (TestEqual(TEXT("Withdrawal under panic issues a rally order"), Pending.size(), size_t(1)))
        TestTrue(TEXT("Rally uses the regiment's rally point"),
            Pending[0].command.order.type == battle::OrderType::Rally &&
            Pending[0].command.order.point == Regiment->rally_point);

    Regiment->panic = false;
    Pending.clear();
    QueueOrder(World, Navigation, Friendly, ERegimentPlayerOrder::Column, {}, Pending, Sequence);
    if (TestEqual(TEXT("A regiment with space can form a travel column"), Pending.size(), size_t(1)))
        TestTrue(TEXT("Travel column uses one file and the compact spacing"),
            Pending[0].command.formation.columns == 1 &&
            Pending[0].command.formation.spacing_m == 1.6f);
    QueueOrder(World, Navigation, Friendly, ERegimentPlayerOrder::Line, {}, Pending, Sequence);
    if (TestEqual(TEXT("Another instruction can restore the line before the next tick"), Pending.size(), size_t(2)))
        TestTrue(TEXT("Restoring the line uses the authored formation"),
            Pending[1].command.formation.columns == 2 &&
            Pending[1].command.formation.spacing_m == 2.f);
    Pending.clear();
    Regiment->formation = {1, 1.6f, .3f};
    World.scenario.obstacles.push_back({-.4f, .8f, .4f, 1.2f, true});
    QueueOrder(World, Navigation, Friendly, ERegimentPlayerOrder::Line, {}, Pending, Sequence);
    TestTrue(TEXT("A column cannot reform into a wall beside it"), Pending.empty());

    QueueOrder(World, Navigation, Friendly, ERegimentPlayerOrder::Skirmishers, {}, Pending, Sequence);
    QueueOrder(World, Navigation, Friendly, ERegimentPlayerOrder::Skirmishers, {}, Pending, Sequence);
    if (TestEqual(TEXT("Two skirmisher toggles reverse one another before the next tick"), Pending.size(), size_t(2)))
        TestTrue(TEXT("The initially deployed screen is recalled and then sent back"),
            !Pending[0].command.skirmishers_enabled && Pending[1].command.skirmishers_enabled);

    auto* Officer = battle::FindUnit(World, {10});
    Officer->pose.position = {};
    Officer->weapon.range = 2.f;
    battle::FindUnit(World, {20})->pose.position = {1.f, -1.f, 0.f};
    battle::FindUnit(World, {30})->pose.position = {10.f, -1.f, 0.f};
    battle::FindUnit(World, {31})->pose.position = {-.5f, 0.f, 0.f};
    TestEqual(TEXT("Personal attack chooses an enemy in reach and in front of the camera"),
        PersonalTarget(World, 0.f).value, uint64(20));
    TestEqual(TEXT("Turning the camera changes the attack direction"),
        PersonalTarget(World, battle::Pi).value, uint64(31));
    World.scenario.obstacles.push_back({.4f, -.7f, .6f, -.3f, true});
    TestFalse(TEXT("A blocked target never redirects a slash to the enemy behind the officer"),
        bool(PersonalTarget(World, 0.f)));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMagicOfficerPickerTest, "RegimentBattle.OfficerPicker.Magic",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMagicOfficerPickerTest::RunTest(const FString&)
{
    using namespace RegimentOfficerOrders;
    using School = battle::MagicSchool;
    auto Scenario = MakeOfficerOrderWorld().scenario;
    const School Schools[] = {School::Fire, School::Grave, School::Wolf, School::Tiger, School::Aurochs};
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Schools); ++Index)
    {
        battle::UnitSpec Caster;
        Caster.id = {uint64(40 + Index)};
        Scenario.units.push_back(Caster);
        auto& Officer = Scenario.officers.emplace_back();
        Officer.id = {uint64(4 + Index)};
        Officer.unit = Caster.id;
        Officer.magic_school = Schools[Index];
        Officer.magic_circle = Index == 0;
    }
    battle::UnitSpec EnemyMage;
    EnemyMage.id = {50};
    EnemyMage.independent_team = 1;
    Scenario.units.push_back(EnemyMage);
    auto& Enemy = Scenario.officers.emplace_back();
    Enemy.id = {10};
    Enemy.unit = EnemyMage.id;
    Enemy.magic_school = School::Fire;
    auto Created = battle::CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("The picker fixture has a valid world"), bool(Created)))
        return false;
    auto& World = Created.value;
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Schools); ++Index)
    {
        const battle::UnitId Id{uint64(40 + Index)};
        TestEqual(TEXT("Magic choice resolves without a command node"), ResolvePickerUnit(World, MagicPickerNode(Id)).value, Id.value);
    }
    TestFalse(TEXT("Enemy casters are unavailable"), bool(ResolvePickerUnit(World, MagicPickerNode({50}))));
    TestFalse(TEXT("A magic key cannot select a non-caster"), bool(ResolvePickerUnit(World, MagicPickerNode({10}))));
    battle::FindUnit(World, {41})->alive = false;
    TestFalse(TEXT("A dead mage is unavailable"), bool(ResolvePickerUnit(World, MagicPickerNode({41}))));

    battle::Command Acquire;
    Acquire.kind = battle::CommandKind::AcquireControl;
    Acquire.unit = ResolvePickerUnit(World, MagicPickerNode({42}));
    const battle::CommandEnvelope Input{World.tick, 1, Acquire};
    const battle::FlatNavigationService Navigation;
    TestTrue(TEXT("The picker choice is delivered as an ordinary acquire command"),
        bool(battle::Step(World, {&Input, 1}, {}, Navigation)));
    TestEqual(TEXT("The selected shaman becomes controlled"), World.controlled.value, uint64(42));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDragonPossessionTest, "RegimentBattle.OfficerPicker.DragonPossession",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDragonPossessionTest::RunTest(const FString&)
{
    using namespace RegimentOfficerOrders;
    battle::World World;
    auto& Dragon = World.units.emplace_back();
    Dragon.id = {1};
    Dragon.independent_team = 0;
    Dragon.dragon_body_wound_limit = 4;
    auto EnemyDragon = Dragon;
    EnemyDragon.id = {2};
    EnemyDragon.independent_team = 1;
    World.units.push_back(EnemyDragon);
    auto& Soldier = World.units.emplace_back();
    Soldier.id = {3};
    Soldier.independent_team = 0;
    TestEqual(TEXT("An allied dragon resolves without an officer record"),
        ResolvePickerUnit(World, DragonPickerNode({1})).value, uint64(1));
    TestFalse(TEXT("The picker refuses enemy dragons"), bool(ResolvePickerUnit(World, DragonPickerNode({2}))));
    TestFalse(TEXT("The picker refuses generic soldiers"), bool(ResolvePickerUnit(World, DragonPickerNode({3}))));
    World.controlled = {1};
    auto& Controlled = World.units.front();
    Controlled.pose.position = {0.f, 0.f, 1.f};
    Controlled.weapon.range = 5.f;
    Controlled.ranged_attack = battle::WeaponSpec{};
    Controlled.ranged_attack->range = 10.f;
    Controlled.ammunition_remaining = 4;
    World.units[1].pose.position = {12.f, 0.f, 0.f};
    TestEqual(TEXT("Breath reaches past its raw weapon range"), PersonalTarget(World, 0.f, true).value, uint64(2));
    Controlled.ranged_ready_tick = 10;
    TestFalse(TEXT("A cooling breath cannot show a ready target"), bool(PersonalTarget(World, 0.f, true, true)));
    World.units[1].pose.position = {4.f, 0.f, 0.f};
    TestEqual(TEXT("Claws retain their own cooldown"), PersonalTarget(World, 0.f, false, true).value, uint64(2));
    TestFalse(TEXT("Distant breath does not select a claw target"), bool(PersonalTarget(World, 0.f, true)));

    Controlled.pose.position.z = 0.f;
    Controlled.ranged_ready_tick = 0;
    World.units[2].independent_team = 1;
    World.units[2].pose.position = {8.f, 0.f, 0.f};
    TestEqual(TEXT("Primary attack prefers ready claws over an aligned breath target"),
        PersonalTarget(World, 0.f, false, true).value, uint64(2));
    TestEqual(TEXT("Secondary breath targets the farther enemy"),
        PersonalTarget(World, 0.f, true, true).value, uint64(3));
    Controlled.ready_tick = 10;
    TestEqual(TEXT("Primary attack uses breath while claws recover"),
        PersonalTarget(World, 0.f, false, true).value, uint64(3));

    World.units.front().alive = false;
    TestFalse(TEXT("The picker refuses a fallen dragon"), bool(ResolvePickerUnit(World, DragonPickerNode({1}))));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentOfficerFollowSelectionTest, "RegimentBattle.OfficerFollowSelection",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentOfficerFollowSelectionTest::RunTest(const FString& Parameters)
{
    using namespace RegimentOfficerOrders;
    using namespace battle::command;
    auto Scenario = MakeOfficerOrderWorld().scenario;
    Scenario.regiments[2].team = 0;
    battle::UnitSpec GroupOfficer;
    GroupOfficer.id = {40};
    Scenario.units.push_back(GroupOfficer);
    Scenario.officers.push_back({{4}, GroupOfficer.id, 1});
    auto& Hierarchy = Scenario.command_setup.emplace().hierarchy;
    Hierarchy.officers = { {{1}}, {{3}}, {{4}} };
    CommandNode Group;
    Group.id = {100};
    Group.level = Level::Group;
    Group.commander = {4};
    Group.children = {{101}, {103}};
    Hierarchy.nodes.push_back(Group);
    for (auto Id : {uint64(1), uint64(3)})
    {
        CommandNode Leaf;
        Leaf.id = {100 + Id};
        Leaf.parent = Group.id;
        Leaf.regiment = {Id};
        Leaf.commander = {Id};
        Hierarchy.nodes.push_back(Leaf);
    }
    auto Created = battle::CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("The fixture has a valid blue group"), bool(Created)))
        return false;
    auto& World = Created.value;
    TestEqual(TEXT("Default possession prefers a regiment officer"), FindOfficer(World, 0).value, uint64(10));
    TestEqual(TEXT("A group card selects the group officer"), FindOfficer(World, 100).value, uint64(40));
    TestEqual(TEXT("The group officer can command both subordinates"), Regiments(World, {40}).size(), size_t(2));
    TestTrue(TEXT("Fixture acquires the group officer"), battle::AcquireControl(World, {40}) == battle::Status::Ok);

    const battle::FlatNavigationService Navigation;
    {
        auto PreviewWorld = World;
        battle::FindRegiment(PreviewWorld, {1})->pose.position = {0, -6, 0};
        battle::FindRegiment(PreviewWorld, {3})->pose.position = {0, 6, 0};
        PreviewWorld.scenario.obstacles.push_back({-36, -14, -12, 14, false, battle::TerrainFeature::RedoubtInterior});
        const battle::Vec3 Interior{-23, 0, 0};
        const auto Routes = PreviewManeuver(PreviewWorld, Navigation, {1}, Interior, {}, true);
        if (!TestTrue(TEXT("A group can preview two distinct posts"), Routes.size() == 2 &&
            Routes[0].bReachable && Routes[1].bReachable && Routes[0].Goal.position != Routes[1].Goal.position))
            return false;
        std::vector<battle::CommandEnvelope> Commands;
        uint64 Next = 10;
        QueueManeuver(PreviewWorld, Routes, battle::OrderType::MoveTo, battle::MovementPace::Walk,
            Commands, Next, Navigation);
        TestEqual(TEXT("Both regiments can follow their own paths to their posts"),
            std::ranges::count_if(Commands, [](const auto& E) { return E.command.order.type == battle::OrderType::MoveTo &&
                !E.command.order.maneuver_group; }), std::ptrdiff_t(2));
        const auto First = PreviewManeuver(PreviewWorld, Navigation, {1}, Interior, {}, false);
        Commands.clear();
        QueueManeuver(PreviewWorld, First, battle::OrderType::MoveTo, battle::MovementPace::Walk,
            Commands, Next, Navigation);
        const auto Second = PreviewManeuver(PreviewWorld, Navigation, {3}, Interior, {}, false, false, Commands);
        TestTrue(TEXT("The preview reserves a post before the first order is transmitted"),
            First.size() == 1 && Second.size() == 1 && First[0].bReachable && Second[0].bReachable &&
            First[0].Goal.position != Second[0].Goal.position);
    }
    {
        auto PreviewWorld = World;
        // The two independently plotted orders intersect halfway along each route.
        battle::FindRegiment(PreviewWorld, {1})->pose.position = {-5, 0, 0};
        battle::FindRegiment(PreviewWorld, {3})->pose.position = {0, -5, 0};
        auto Across = PreviewManeuver(PreviewWorld, Navigation, {1}, {5, 0, 0}, {}, false);
        auto Crossing = PreviewManeuver(PreviewWorld, Navigation, {3}, {0, 5, 0}, {}, false);
        if (Across.empty() || Crossing.empty())
            return false;
        std::vector<FManeuverRoute> GroupRoutes{Across.front(), Crossing.front()};
        for (auto& Route : GroupRoutes)
            Route.bIndependentRoute = true;
        std::vector<battle::CommandEnvelope> GroupOrders;
        uint64 GroupSequence = 1;
        CheckManeuverConflicts(PreviewWorld, Navigation, GroupRoutes, battle::OrderType::MoveTo,
            battle::MovementPace::Walk, {});
        QueueManeuver(PreviewWorld, GroupRoutes, battle::OrderType::MoveTo, battle::MovementPace::Walk,
            GroupOrders, GroupSequence, Navigation);
        if (TestEqual(TEXT("One gesture queues two moves and the temporary hold"), GroupOrders.size(), size_t(3)))
        {
            const auto& Lead = GroupOrders[0].command.order;
            const auto& Hold = GroupOrders[1].command.order;
            const auto& Waiting = GroupOrders[2].command.order;
            TestTrue(TEXT("The crossing member waits until the first footprint passes"),
                Hold.type == battle::OrderType::Hold && Hold.delivery_tick == PreviewWorld.tick &&
                Hold.recipient == Waiting.recipient && Hold.point == GroupRoutes[1].Start.position &&
                Waiting.delivery_tick > Lead.delivery_tick && Waiting.delivery_tick - Lead.delivery_tick == GroupRoutes[1].WaitTicks);
            TestTrue(TEXT("Both orders retain their assigned destinations"),
                Lead.point == GroupRoutes[0].Goal.position && Waiting.point == GroupRoutes[1].Goal.position);
        }
        GroupRoutes[1].Goal = GroupRoutes[0].Goal;
        GroupRoutes[1].Path.back() = GroupRoutes[1].Goal;
        CheckManeuverConflicts(PreviewWorld, Navigation, GroupRoutes, battle::OrderType::MoveTo,
            battle::MovementPace::Walk, {});
        TestTrue(TEXT("A permanently occupied destination marks the group conflict"),
            std::ranges::any_of(GroupRoutes, [](const auto& R) { return !R.bReachable && R.TrafficConflict; }));
        GroupOrders.clear();
        QueueManeuver(PreviewWorld, GroupRoutes, battle::OrderType::MoveTo, battle::MovementPace::Walk,
            GroupOrders, GroupSequence, Navigation);
        TestTrue(TEXT("A blocked group does not submit a partial order"), GroupOrders.empty());
        std::vector<battle::CommandEnvelope> Commands;
        uint64 Next = 10;
        QueueManeuver(PreviewWorld, Across, battle::OrderType::MoveTo, battle::MovementPace::Walk,
            Commands, Next, Navigation);
        if (!TestEqual(TEXT("First plotted order is accepted"), Commands.size(), size_t(1)))
            return false;
        auto Before = Crossing;
        CheckManeuverConflicts(PreviewWorld, Navigation, Crossing, battle::OrderType::MoveTo,
            battle::MovementPace::Walk, Commands);
        TestTrue(TEXT("A simultaneous crossing is shown as blocked"), !Crossing.empty() &&
            Crossing.front().TrafficConflict && !Crossing.front().bReachable &&
            Crossing.front().TrafficConflict->Other == battle::RegimentId{1} &&
            Crossing.front().TrafficConflict->Seconds > 1.f);
        QueueManeuver(PreviewWorld, Before, battle::OrderType::MoveTo, battle::MovementPace::Walk,
            Commands, Next, Navigation);
        TestTrue(TEXT("Submission rechecks conflicts without consuming a sequence"),
            Commands.size() == 1 && Next == 11);
        battle::FindRegiment(PreviewWorld, {3})->speed = .2f;
        CheckManeuverConflicts(PreviewWorld, Navigation, Before, battle::OrderType::MoveTo,
            battle::MovementPace::Walk, Commands);
        TestTrue(TEXT("The crossing clears when the slower regiment arrives later"),
            !Before.empty() && Before.front().bReachable);
        QueueManeuver(PreviewWorld, Before, battle::OrderType::MoveTo, battle::MovementPace::Walk,
            Commands, Next, Navigation);
        TestEqual(TEXT("Both time-separated orders can be issued"), Commands.size(), size_t(2));
    }
    {
        auto PreviewWorld = World;
        battle::FindRegiment(PreviewWorld, {3})->pose.position = {0.f, 5.f, 0.f};
        const auto Plan = PreviewManeuver(PreviewWorld, Navigation, {1}, {0, 5, 0}, {}, true);
        if (TestEqual(TEXT("The group preview includes both subordinates"), Plan.size(), size_t(2)))
        {
            TestTrue(TEXT("The direct shift can pass through a vacated friendly footprint"),
                Plan[0].bReachable && Plan[1].bReachable && Plan[0].Goal.position == battle::Vec3{0, 5, 0}
                && Plan[1].Goal.position == battle::Vec3{0, 10, 0});
            std::vector<battle::CommandEnvelope> Batch;
            uint64 BatchSequence = 1;
            QueueManeuver(PreviewWorld, Plan, battle::OrderType::MoveTo, battle::MovementPace::Walk, Batch, BatchSequence, Navigation);
            if (TestEqual(TEXT("Both orders are issued"), Batch.size(), size_t(2)))
                TestTrue(TEXT("The accepted maneuver has one group and a common delivery tick"),
                    Batch[0].command.order.maneuver_group && Batch[0].command.order.maneuver_group == Batch[1].command.order.maneuver_group
                    && Batch[0].command.order.delivery_tick == Batch[1].command.order.delivery_tick);
        }
    }
    std::vector<battle::CommandEnvelope> Pending;
    uint64 Sequence = 1;
    for (auto Id : {uint64(1), uint64(3), uint64(1)})
        QueueOrder(World, Navigation, {Id}, ERegimentPlayerOrder::Follow, {}, Pending, Sequence);
    TestTrue(TEXT("BattleCore consumes the three group follow packets"), bool(battle::Step(World, Pending, {}, Navigation)));
    TestEqual(TEXT("Switching back to a previously selected subgroup makes it follow again"),
        battle::FindRegiment(World, {1})->following_officer.value, uint64(40));
    TestFalse(TEXT("The other subgroup hands back to AI"), bool(battle::FindRegiment(World, {3})->following_officer));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentRankOrdersTest, "RegimentBattle.Officers.RankOrders",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentRankOrdersTest::RunTest(const FString&)
{
    using namespace RegimentOfficerOrders;
    using Order = ERegimentPlayerOrder;
    using battle::RankPriority;
    const battle::FlatNavigationService Navigation;
    const battle::RegimentId Friendly{1};
    auto Setup = MakeOfficerOrderWorld().scenario;
    auto Foot = Setup.units[0];
    Foot.id = {12};
    Setup.units.push_back(Foot);
    Setup.units[1].ranged_weapon = battle::RangedWeapon::Bow;
    Setup.rules.mixed_rank_tactics = true;
    Setup.regiments[0].skirmisher_count = 0;
    Setup.regiments[0].formation.columns = 1;
    Setup.regiments[1].pose.position.x = 70.f;
    auto Created = battle::CreateWorld(Setup, 42);
    if (!TestTrue(TEXT("Mixed company deploys"), bool(Created)))
        return false;
    auto& World = Created.value;
    if (!TestTrue(TEXT("Possesses the company commander"), battle::AcquireControl(World, {10}) == battle::Status::Ok))
        return false;

    const auto State = [&](std::span<const battle::CommandEnvelope> Pending = {})
    {
        return DescribeOrder(World, *battle::FindRegiment(World, Friendly), Pending, false);
    };
    TestTrue(TEXT("The command panel offers rank choices for mixed infantry"), State().bCanSetRanks);
    std::vector<battle::CommandEnvelope> Pending;
    uint64 Sequence = 1;
    TestFalse(TEXT("Foreign regiments cannot be given a rank order"),
        QueueOrder(World, Navigation, {2}, Order::RankRanged, {}, Pending, Sequence).IsEmpty());
    TestTrue(TEXT("The officer can put shooters in front"),
        QueueOrder(World, Navigation, Friendly, Order::RankRanged, {}, Pending, Sequence).IsEmpty());
    if (!TestEqual(TEXT("A single authorized order is queued"), Pending.size(), size_t(1)))
        return false;
    TestTrue(TEXT("The queued command specifies ranged front"),
        Pending.front().command.kind == battle::CommandKind::SetRankPriority &&
        Pending.front().command.rank_priority == RankPriority::RangedFront);
    TestTrue(TEXT("The sheet highlights the requested order while it is pending"),
        State(Pending).RankOrder == Order::RankRanged &&
        State(Pending).Delivery == ERegimentOrderDelivery::Queued);
    if (TestTrue(TEXT("The simulation receives the change"), bool(battle::Step(World, Pending, {}, Navigation))))
    {
        TestTrue(TEXT("The order is retained after the simulation step"),
            battle::FindRegiment(World, Friendly)->rank_priority == RankPriority::RangedFront);
        TestTrue(TEXT("The officer can hand rank decisions back to the AI"),
            State().RankOrder == Order::RankRanged);
        Pending.clear();
        QueueOrder(World, Navigation, Friendly, Order::RankAuto, {}, Pending, Sequence);
        TestTrue(TEXT("Automatic mode is queued for the same regiment"),
            Pending.size() == 1 && Pending.front().command.regiment == Friendly &&
            Pending.front().command.rank_priority == RankPriority::Automatic);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAirborneArtilleryTargetTest, "RegimentBattle.Presentation.AirborneArtilleryTarget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAirborneArtilleryTargetTest::RunTest(const FString&)
{
    battle::World World;
    auto& Battery = World.regiments.emplace_back();
    Battery.id = {1};
    Battery.units = {{1}};
    auto& Riders = World.regiments.emplace_back();
    Riders.id = {2};
    Riders.team = 1;
    Riders.flight_capable = true;
    Riders.units = {{2}};
    auto& Gun = World.units.emplace_back();
    Gun.id = {1};
    Gun.regiment = {1};
    Gun.platform = battle::BattlePlatform::Catapult;
    auto& Pegasus = World.units.emplace_back();
    Pegasus.id = {2};
    Pegasus.regiment = {2};
    Pegasus.troop = battle::UnitTroop::Mounted;
    Pegasus.pose.position.z = 8.f;
    const auto& Source = World.regiments[0];
    const auto& Target = World.regiments[1];

    TestTrue(TEXT("A catapult cannot aim at an airborne Pegasus"),
        RegimentOfficerOrders::FireTargetAboveArtillery(World, Source, Target, Pegasus.id));
    Pegasus.pose.position.z = 0.f;
    TestFalse(TEXT("The same target becomes available after landing"),
        RegimentOfficerOrders::FireTargetAboveArtillery(World, Source, Target, Pegasus.id));
    Pegasus.pose.position.z = 8.f;
    World.units[0].platform = battle::BattlePlatform::None;
    World.units[0].archer = true;
    TestFalse(TEXT("Archers can aim at an airborne Pegasus"),
        RegimentOfficerOrders::FireTargetAboveArtillery(World, Source, Target, Pegasus.id));
    return !HasAnyErrors();
}
#endif
