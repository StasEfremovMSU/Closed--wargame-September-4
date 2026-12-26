#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentBattleField.h"
#include "RegimentMissionProgress.h"
#include "RegimentMissionScenario.h"
#include "RegimentMissionTutorial.h"
#include "RegimentOfficerOrders.h"
#include "RegimentOfficerSettings.h"
#include "RegimentTacticalSpellTarget.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Combat.h"
#include "battle/command/FrontPlan.h"
#include "battle/FortressSiege.h"
#include "battle/Control.h"
#include "battle/OfficerPresence.h"
#include "battle/Magic.h"
#include "battle/Simulation.h"
THIRD_PARTY_INCLUDES_END

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTutorialSafetyTest, "RegimentBattle.Tutorials.PracticeSafety",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTutorialSafetyTest::RunTest(const FString&)
{
    for (auto Lesson : {ERegimentTutorial::Infantry, ERegimentTutorial::Artillery, ERegimentTutorial::Cavalry})
    {
        FMissionPreset Preset;
        if (!RegimentMissionTutorial::Load(Lesson, Preset))
            return false;
        auto Created = battle::CreateWorld(BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart), 42);
        if (!TestTrue(TEXT("The practice field opens"), bool(Created)))
            return false;
        auto& World = Created.value;
        FRegimentMissionProgress Progress(Preset, World);
        const auto Officer = RegimentOfficerOrders::FindOfficer(World, 1);
        auto Nav = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
        if (!TestTrue(TEXT("The trainee takes command"), battle::AcquireControl(World, Officer) == battle::Status::Ok))
            return false;
        Progress.Update(World);
        const auto Opening = Progress.Status(World).ToString();
        int32 Launched = 0;
        for (int32 Tick = 0; Tick < 2400 && World.outcome == battle::BattleOutcome::Running; ++Tick)
        {
            if (!TestTrue(TEXT("The waiting lesson simulates"), bool(battle::Step(World, {}, {}, Nav))))
                return false;
            Progress.Update(World);
            for (const auto& Event : World.events)
            {
                if ((Event.kind == battle::EventKind::AttackLaunched && ++Launched <= 3) ||
                    (Event.kind == battle::EventKind::Died && (Event.target == Officer || Event.source == Officer)))
                {
                    const auto* Source = battle::FindUnit(World, Event.source);
                    AddInfo(FString::Printf(TEXT("%s tick %llu event %d %llu (regiment %llu) -> %llu %s"),
                        *Preset.Name, World.tick, int(Event.kind), Event.source.value,
                        Source ? Source->regiment.value : 0, Event.target.value, UTF8_TO_TCHAR(Event.reason.c_str())));
                }
            }
        }
        TestEqual(Preset.Name + TEXT(" waits without attacks"), Launched, 0);
        TestTrue(Preset.Name + TEXT(" keeps the trainee and the current task"), World.controlled == Officer &&
            World.outcome == battle::BattleOutcome::Running && Progress.Status(World).ToString() == Opening);
        if (Lesson != ERegimentTutorial::Infantry)
            continue;
        const auto* Targets = battle::FindRegiment(World, {MissionRegimentsPerTeam + 1});
        TArray<float> Columns;
        float Depth = 0.f;
        for (const auto Id : Targets->units)
        {
            const auto At = battle::FindUnit(World, Id)->pose.position;
            Depth = FMath::Max(Depth, FMath::Abs(At.x - Targets->pose.position.x));
            Columns.Add(At.y);
        }
        Columns.Sort();
        TestTrue(TEXT("All practice boards including staff stand in one row"), Columns.Num() >= 9 && Depth < .05f);
        for (int32 Index = 1; Index < Columns.Num(); ++Index)
            if (!TestTrue(TEXT("Adjacent boards have clear space"), Columns[Index] - Columns[Index - 1] > 1.f))
                break;
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTutorialDeploymentTest, "RegimentBattle.Tutorials.Deployment",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTutorialDeploymentTest::RunTest(const FString&)
{
    const auto Lessons = RegimentMissionTutorial::Lessons();
    TestEqual(TEXT("The academy offers twelve lessons"), Lessons.Num(), 12);
    for (const auto& Lesson : Lessons)
    {
        FMissionPreset Preset;
        if (!TestTrue(TEXT("The lesson opens an authored preset"), RegimentMissionTutorial::Load(Lesson.Id, Preset)))
            return false;
        FText Error;
        if (!TestTrue(FString::Printf(TEXT("%s: %s"), *Preset.Name, *Error.ToString()),
            RegimentMissionPresets::Validate(Preset, Error)))
            return false;
        const auto Opening = MakeMissionOpening(Preset);
        auto Created = battle::CreateWorld(BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart), 42);
        if (!TestTrue(TEXT("BattleCore accepts the actual lesson deployment"), bool(Created)))
            return false;
        auto& World = Created.value;
        FRegimentMissionProgress Progress(Preset, World);
        TestFalse(TEXT("The opening instruction is visible"), Progress.Status(World).IsEmpty());
        auto* Formation = battle::FindRegiment(World, {1});
        if (!TestNotNull(TEXT("Blue regiment 1 deploys"), Formation))
            return false;
        if (Lesson.Id == ERegimentTutorial::Infantry)
        {
            TestTrue(TEXT("Infantry starts in the officer"), Progress.StartsPossessed());
            TestEqual(TEXT("The infantry lesson fields 30 people in its regiment"), Formation->initial_count, uint64(30));
            const auto Officer = RegimentOfficerOrders::FindOfficer(World, 0);
            if (!TestTrue(TEXT("The starting officer can be possessed"), battle::AcquireControl(World, Officer) == battle::Status::Ok))
                return false;
            Progress.Update(World);
            const auto Initial = Progress.Status(World).ToString();
            auto Nav = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
            battle::Command Move;
            Move.kind = battle::CommandKind::MoveControlledUnit;
            Move.unit = Officer;
            Move.velocity = {3.f, 0.f, 0.f};
            for (int32 Index = 0; Index < 40; ++Index)
            {
                TestTrue(TEXT("The officer moves in the simulated field"),
                    bool(battle::ApplyControlCommand(World, Move) == battle::Status::Ok &&
                        battle::Step(World, {}, {}, Nav)));
                Progress.Update(World);
            }
            TestTrue(TEXT("Walking unlocks the Follow instruction"), Progress.Status(World).ToString() != Initial);
            Move.kind = battle::CommandKind::SetRegimentFollowing;
            Move.regiment = {1};
            Move.follow_enabled = true;
            const auto BeforeFollow = Progress.Status(World).ToString();
            TestTrue(TEXT("The regiment accepts Follow"), battle::ApplyControlCommand(World, Move) == battle::Status::Ok);
            Progress.Update(World);
            TestTrue(TEXT("Follow unlocks the march column instruction"), Progress.Status(World).ToString() != BeforeFollow);
            TestTrue(TEXT("The second red regiment remains hidden before the firing drill"),
                Progress.HidesRegiment({MissionRegimentsPerTeam + 2}));

            std::vector<battle::CommandEnvelope> Pending;
            uint64 Sequence = 1;
            const auto DoStep = [&]
            {
                const auto Stepped = battle::Step(World, Pending, {}, Nav);
                Pending.clear();
                if (!Stepped)
                    return false;
                Progress.Update(World);
                return true;
            };
            const auto Queue = [&](ERegimentPlayerOrder Order, std::optional<battle::Vec3> Point = std::nullopt)
            {
                const auto Notice = RegimentOfficerOrders::QueueOrder(World, Nav, {1}, Order, Point, Pending, Sequence);
                return TestTrue(Notice.ToString(), !Pending.empty()) && DoStep();
            };
            if (!Queue(ERegimentPlayerOrder::Column))
                return false;
            if (!TestTrue(TEXT("An actual column gets a marker for lining up with the bridge"),
                Progress.TutorialMarker().has_value()))
                return false;

            Move.kind = battle::CommandKind::MoveControlledUnit;
            TArray<FString> CrossingTrace;
            for (int32 Index = 0; Index < 800 && Progress.TutorialMarker(); ++Index)
            {
                const auto Direction = Progress.TutorialMarker()->center - battle::FindUnit(World, Officer)->pose.position;
                const float Distance = battle::Length(Direction);
                Move.velocity = Distance > .15f ? Direction * (FMath::Min(3.f, Distance * 8.f) / Distance)
                    : battle::Vec3{};
                if (!TestTrue(TEXT("The officer keeps control throughout the crossing"),
                    battle::ApplyControlCommand(World, Move) == battle::Status::Ok && DoStep() && World.controlled == Officer))
                    return false;
                if (std::ranges::any_of(World.events, [](const auto& Event)
                    { return Event.kind == battle::EventKind::AttackLaunched; }))
                {
                    AddError(TEXT("No attacks during the crossing"));
                    return false;
                }
                if (Index % 100 == 99)
                {
                    const auto* Leader = battle::FindUnit(World, Officer);
                    const auto UnitsOnFarBank = std::ranges::count_if(Formation->units, [&](battle::UnitId Id)
                    { return battle::FindUnit(World, Id)->pose.position.x >= 7.f; });
                    CrossingTrace.Add(FString::Printf(
                        TEXT("Tick %llu: officer (%.2f, %.2f) bearing %.2f, regiment (%.2f, %.2f) bearing %.2f, following %llu, path %d/%d, files %u, far bank %d"),
                        World.tick, Leader->pose.position.x, Leader->pose.position.y, Leader->pose.yaw,
                        Formation->pose.position.x, Formation->pose.position.y, Formation->pose.yaw,
                        Formation->following_officer.value, int32(Formation->waypoint), int32(Formation->route.size()),
                        Formation->formation.columns, int32(UnitsOnFarBank)));
                }
            }
            if (!TestTrue(TEXT("The actual following formation crosses the selected bridge in column"),
                !Progress.TutorialMarker() && Formation->pose.position.x >= 13.f))
            {
                for (const auto& Line : CrossingTrace)
                    AddInfo(Line);
                return false;
            }
            Move.velocity = {};
            if (battle::ApplyControlCommand(World, Move) != battle::Status::Ok || !Queue(ERegimentPlayerOrder::Line))
                return false;
            using Position = battle::RegimentFollowPosition;
            const auto* Leader = battle::FindUnit(World, Officer);
            const auto RankMarker = Progress.TutorialMarker();
            if (!RankMarker)
                return false;
            if (!TestTrue(TEXT("Forming a line marks the front command post"),
                battle::Distance(RankMarker->center, battle::RankCommandPost(*Formation, Position::FrontRank).position) < 1.f))
                return false;
            if (Formation->following_officer && !Queue(ERegimentPlayerOrder::Follow))
                return false;
            const auto BeforeFront = Progress.Status(World).ToString();
            for (int32 Index = 0; Index < 180 && !battle::CanEnterFrontRank(World, *Formation, *Leader); ++Index)
            {
                const auto Direction = Progress.TutorialMarker()->center - Leader->pose.position;
                Move.velocity = battle::Length(Direction) > .1f ? Direction * (3.f / battle::Length(Direction)) : battle::Vec3{};
                if (battle::ApplyControlCommand(World, Move) != battle::Status::Ok || !DoStep())
                    return false;
            }
            if (!Queue(ERegimentPlayerOrder::Follow))
                return false;
            for (auto Rank : {Position::FrontRank, Position::RearRank})
            {
                const auto BeforeRank = Rank == Position::FrontRank ? BeforeFront : Progress.Status(World).ToString();
                if (Rank == Position::RearRank && !Queue(ERegimentPlayerOrder::FollowRearRank))
                    return false;
                for (int32 Index = 0; Index < 220 && !battle::ReadyCommandRankRegiment(World); ++Index)
                    if (!DoStep())
                        return false;
                if (!TestTrue(TEXT("F and Shift+F put the trainee into the requested rank"),
                    battle::ReadyCommandRankRegiment(World) == Formation && Formation->follow_position == Rank))
                    return false;
                TestTrue(TEXT("The confirmed rank advances the exercise"), Progress.Status(World).ToString() != BeforeRank);
            }
            if (!TestTrue(TEXT("A real firing line reveals the practice targets"), Progress.TutorialMarker().has_value()) ||
                !Queue(ERegimentPlayerOrder::Hold))
                return false;
            const battle::RegimentId LiveEnemy{MissionRegimentsPerTeam + 2};
            const float EnemyStart = battle::FindRegiment(World, LiveEnemy)->pose.position.x;
            int32 Shots = 0;
            int32 Hits = 0;
            TArray<FString> EnemyOrders;
            for (int32 Index = 0; Index < 1250 && Progress.HidesRegiment(LiveEnemy); ++Index)
            {
                if (!DoStep())
                    return false;
                for (const auto& Event : World.events)
                {
                    if (Event.regiment == LiveEnemy && (Event.kind == battle::EventKind::OrderChanged ||
                        Event.kind == battle::EventKind::CommandRejected) && EnemyOrders.Num() < 18)
                        EnemyOrders.Add(FString::Printf(TEXT("Enemy tick %llu: %s"), World.tick, UTF8_TO_TCHAR(Event.reason.c_str())));
                    if (Event.projectile)
                    {
                        const auto* Source = battle::FindUnit(World, Event.source);
                        if (!Source || Source->regiment != Formation->id)
                            continue;
                        Shots += Event.kind == battle::EventKind::AttackLaunched;
                        Hits += Event.kind == battle::EventKind::Hit;
                    }
                }
            }
            const auto Enemy = Progress.TutorialMarker();
            if (!TestTrue(TEXT("Infantry fire releases the second regiment and its real movement reveals it"),
                !Progress.HidesRegiment(LiveEnemy) && Enemy && Enemy->center.x < EnemyStart - 3.f))
            {
                const auto* Opponent = battle::FindRegiment(World, LiveEnemy);
                const auto* Targets = battle::FindRegiment(World, {MissionRegimentsPerTeam + 1});
                const auto* Shooter = Formation->units.empty() ? nullptr : battle::FindUnit(World, Formation->units.back());
                AddInfo(Progress.Status(World).ToString());
                AddInfo(FString::Printf(
                    TEXT("Volley %d shots %d hits, ally XY %.1f %.1f yaw %.2f following %llu order %d/%d path %d/%d, enemy XY %.1f %.1f path %d/%d order %d/%d, targets %d, firearm ready at %llu, tick %llu"),
                    Shots, Hits, Formation->pose.position.x, Formation->pose.position.y, Formation->pose.yaw,
                    Formation->following_officer.value, Formation->order ? int32(Formation->order->type) : -1,
                    Formation->order ? int32(Formation->order->status) : -1, int32(Formation->waypoint), int32(Formation->route.size()),
                    Opponent->pose.position.x, Opponent->pose.position.y, int32(Opponent->waypoint), int32(Opponent->route.size()),
                    Opponent->order ? int32(Opponent->order->type) : -1, Opponent->order ? int32(Opponent->order->status) : -1,
                    int32(Targets->units.size()), Shooter ? Shooter->ready_tick : 0, World.tick));
                for (const auto& Line : EnemyOrders)
                    AddInfo(Line);
                return false;
            }
            const auto BeforeAssault = Progress.Status(World).ToString();
            if (!Queue(ERegimentPlayerOrder::MeleeAssault, Enemy->center))
                return false;
            bool bMeleeHit = false;
            unsigned AssaultShots = 0;
            for (int32 Index = 0; Index < 450 && Progress.Status(World).ToString() == BeforeAssault; ++Index)
            {
                if (!DoStep())
                    return false;
                for (const auto& Event : World.events)
                {
                    const auto* Source = battle::FindUnit(World, Event.source);
                    const auto* TargetUnit = battle::FindUnit(World, Event.target);
                    if (!Source || Source->regiment != Formation->id)
                        continue;
                    AssaultShots += Event.kind == battle::EventKind::AttackLaunched && Event.projectile;
                    bMeleeHit |= Event.kind == battle::EventKind::Hit && !Event.projectile &&
                        TargetUnit && TargetUnit->regiment == LiveEnemy;
                }
            }
            TestEqual(TEXT("The assaulting line does not fire another volley"), AssaultShots, 0u);
            if (!TestTrue(TEXT("The chosen enemy actually takes a melee hit before the exercise can advance"), bMeleeHit))
                return false;
            const auto Fallback = Progress.TutorialMarker();
            if (!TestTrue(TEXT("Melee contact opens the retreat phase"), Fallback &&
                Fallback->center.x < Formation->pose.position.x - 2.f &&
                Formation->rally_point == Fallback->center))
                return false;
            if (Formation->melee_engaged || Formation->panic)
            {
                if (!Queue(ERegimentPlayerOrder::Withdraw))
                    return false;
            }
            else
            {
                const auto Routes = RegimentOfficerOrders::PreviewManeuver(
                    World, Nav, {1}, Fallback->center, {}, false, true);
                const auto Notice = RegimentOfficerOrders::QueueManeuver(
                    World, Routes, battle::OrderType::FallBack, battle::MovementPace::March, Pending, Sequence, Nav);
                if (!TestTrue(Notice.ToString(), !Pending.empty()) || !DoStep())
                    return false;
            }
            for (int32 Index = 0; Index < 200 && World.outcome == battle::BattleOutcome::Running; ++Index)
                if (!DoStep())
                    return false;
            TestTrue(TEXT("A real fallback ends the infantry exercise"),
                World.outcome == battle::BattleOutcome::Victory && World.winner_team == 0);
        }
        if (Lesson.Id == ERegimentTutorial::Cavalry)
        {
            TestFalse(TEXT("Cavalry starts on the map"), Progress.StartsPossessed());
            TestTrue(TEXT("The infantry reserve awaits cavalry's release"), Progress.AwaitsReserveRelease({2}));
            const auto OpeningInstruction = Progress.Status(World).ToString();
            const auto WrongOfficer = RegimentOfficerOrders::FindOfficer(World, 2);
            TestTrue(TEXT("A reserve officer can be inspected on the map"),
                battle::AcquireControl(World, WrongOfficer) == battle::Status::Ok);
            Progress.Update(World);
            TestEqual(TEXT("The reserve cannot substitute for the cavalry officer"),
                Progress.Status(World).ToString(), OpeningInstruction);
            const auto HorseOfficer = RegimentOfficerOrders::FindOfficer(World, 1);
            TestTrue(TEXT("The blue cavalry officer can be taken from the map"),
                battle::AcquireControl(World, HorseOfficer) == battle::Status::Ok);
            Progress.Update(World);
            TestTrue(TEXT("Possessing the cavalry officer reveals the first exercise marker"),
                Progress.TutorialMarker().has_value());
        }
        if (Lesson.Id == ERegimentTutorial::Command)
        {
            TestFalse(TEXT("Command training starts on the map"), Progress.StartsPossessed());
            TestTrue(TEXT("The command exercise presents several groups"), World.command_state &&
                std::ranges::count_if(World.command_state->hierarchy.nodes, [](const auto& Node)
                { return Node.team == 0 && Node.level == battle::command::Level::Group; }) == 3);
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTutorialArtilleryTest, "RegimentBattle.Tutorials.Artillery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTutorialArtilleryTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!RegimentMissionTutorial::Load(ERegimentTutorial::Artillery, Preset))
        return false;
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart), 42);
    if (!TestTrue(TEXT("The battery and targets deploy"), bool(Created)))
        return false;
    auto& World = Created.value;
    FRegimentMissionProgress Progress(Preset, World);
    const auto Gun = std::ranges::find_if(World.units, [](const auto& Unit)
    { return Unit.regiment == battle::RegimentId{1} && Unit.platform == battle::BattlePlatform::FieldGun; });
    const auto Target = std::ranges::find_if(World.units, [](const auto& Unit)
    { return Unit.regiment == battle::RegimentId{7} && Unit.slot_index == 0; });
    if (!TestTrue(TEXT("The lesson contains a distant opposing formation and a working gun"),
        Gun != World.units.end() && Target != World.units.end() &&
        battle::Distance(Gun->pose.position, Target->pose.position) >= 80.f))
        return false;

    auto Nav = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
    battle::UnitId Station;
    const auto Step = [&](std::span<const battle::CommandEnvelope> Commands = {})
    {
        if (!battle::Step(World, Commands, {}, Nav))
            return false;
        Progress.Update(World, false, Station, Commands);
        return true;
    };
    const uint32 Ammo = Gun->ammunition_remaining;
    if (!TestTrue(TEXT("The static drill simulates before the officer is taken"), Step()))
        return false;
    TestEqual(TEXT("An unattended tutorial gun does not fire"), Gun->ammunition_remaining, Ammo);

    const auto Officer = RegimentOfficerOrders::FindOfficer(World, 1);
    if (!TestTrue(TEXT("Taking the battery's officer is possible"), battle::AcquireControl(World, Officer) == battle::Status::Ok))
        return false;
    Progress.Update(World);
    if (!TestTrue(TEXT("The occupied battery simulates while waiting for an order"), Step()))
        return false;
    TestEqual(TEXT("The possessed battery waits for the player"), Gun->ammunition_remaining, Ammo);
    TestTrue(TEXT("The first instruction marks the station, not the opponent"), Progress.TutorialMarker() &&
        battle::Distance(Progress.TutorialMarker()->center, Gun->pose.position) < 1.f);

    battle::Command Fire;
    Fire.kind = battle::CommandKind::FireFieldGun;
    Fire.unit = Officer;
    Fire.target = Target->id;
    Fire.order.target_unit = Gun->id;
    auto Wrong = World;
    auto Unmanned = Progress;
    const battle::CommandEnvelope Bypass{World.tick, 1, Fire};
    const std::span<const battle::CommandEnvelope> Input(&Bypass, 1);
    if (!battle::Step(Wrong, Input, {}, Nav))
        return false;
    Unmanned.Update(Wrong, false, {}, Input);
    for (int32 Tick = 0; Tick < 60; ++Tick)
    {
        if (!battle::Step(Wrong, {}, {}, Nav))
            return false;
        Unmanned.Update(Wrong);
    }
    TestTrue(TEXT("A shot without station interaction cannot finish the drill"), Wrong.outcome == battle::BattleOutcome::Running);
    auto LastRound = World;
    auto Retry = Progress;
    auto* LastGun = battle::FindUnit(LastRound, Gun->id);
    LastGun->ammunition_remaining = 1;
    if (!battle::Step(LastRound, Input, {}, Nav))
        return false;
    Retry.Update(LastRound, false, LastGun->id, Input);
    const auto Flight = std::ranges::find_if(LastRound.attacks, [&](const auto& Shot) { return Shot.source == LastGun->id; });
    if (!TestTrue(TEXT("A real last round is pending"), Flight != LastRound.attacks.end() && !LastGun->ammunition_remaining))
        return false;
    // Force the miss branch of this launch independently of the scenario's random seed.
    Flight->hit = false;
    for (int32 Tick = 0; Tick < 60 && !LastGun->ammunition_remaining; ++Tick)
    {
        if (!battle::Step(LastRound, {}, {}, Nav))
            return false;
        Retry.Update(LastRound, false, LastGun->id);
    }
    TestTrue(TEXT("Missing the final round leaves a retry, with the current cooldown intact"),
        LastRound.outcome == battle::BattleOutcome::Running && LastGun->ammunition_remaining &&
        LastGun->ready_tick > LastRound.tick);
    Station = Target->id;
    if (!Step() || !TestTrue(TEXT("An unrelated station cannot start the drill"), Progress.TutorialMarker() &&
        Progress.TutorialMarker()->center == Gun->pose.position))
        return false;
    Station = Gun->id;
    if (!Step() || !TestTrue(TEXT("Explicit entry reveals the practice formation"), Progress.TutorialMarker() &&
        Progress.TutorialMarker()->center == battle::FindRegiment(World, Target->regiment)->pose.position))
        return false;
    Station = {};
    if (!Step() || !TestTrue(TEXT("Exit offers re-entry"), Progress.TutorialMarker() &&
        Progress.TutorialMarker()->center == Gun->pose.position))
        return false;
    Station = Gun->id;
    for (uint32 Round = 0; Round < Ammo && World.outcome == battle::BattleOutcome::Running; ++Round)
    {
        const battle::CommandEnvelope Packet{World.tick, uint64(Round) + 1, Fire};
        if (!TestTrue(TEXT("The officer's manual fire command advances the battle"),
            Step(std::span<const battle::CommandEnvelope>(&Packet, 1))))
            return false;
        if (!TestEqual(TEXT("The command consumes one real artillery round"), Gun->ammunition_remaining, Ammo - Round - 1))
            return false;
        TestTrue(TEXT("The long-distance launch advances without completing the exercise"),
            std::ranges::any_of(World.events, [Gun](const auto& Event)
            { return Event.kind == battle::EventKind::AttackLaunched && Event.source == Gun->id &&
                Event.reason == battle::FieldGunRoundShotReason; }) && World.outcome == battle::BattleOutcome::Running);
        while (World.outcome == battle::BattleOutcome::Running && World.tick < Gun->ready_tick)
            if (!TestTrue(TEXT("A fired round resolves during live simulation"), Step()))
                return false;
    }
    TestTrue(TEXT("A manually fired round hitting the opposing regiment completes the lesson"),
        World.outcome == battle::BattleOutcome::Victory && World.winner_team == 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTutorialChargeTest, "RegimentBattle.Tutorials.Charge",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTutorialChargeTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!TestTrue(TEXT("Lesson 8 opens independently of cavalry and reserve"),
        RegimentMissionTutorial::Load(ERegimentTutorial(8), Preset)))
        return false;
    for (const bool bRetry : {false, true})
    {
        auto Created = battle::CreateWorld(BuildPresetBattle(Preset, MakeMissionOpening(Preset),
            EMissionDeployment::AuthoredStart), 42);
        if (!TestTrue(TEXT("Charge lesson deploys"), bool(Created)))
            return false;
        auto& World = Created.value;
        FRegimentMissionProgress Progress(Preset, World);
        const auto* Horse = battle::FindRegiment(World, {1});
        const auto* Target = battle::FindRegiment(World, {MissionRegimentsPerTeam + 1});
        const auto Officer = RegimentOfficerOrders::ResolvePickerUnit(World, Progress.InitialCommander());
        const auto* Rider = battle::FindUnit(World, Officer);
        if (!TestTrue(TEXT("A heavy cavalry commander starts opposite one thin rank"),
            Progress.StartsPossessed() && Horse && Target && Target->units.size() == Target->formation.columns &&
            Rider && Rider->regiment == Horse->id && Rider->cavalry == battle::CavalryClass::Heavy &&
            battle::AcquireControl(World, Officer) == battle::Status::Ok))
            return false;
        auto Nav = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
        std::vector<battle::CommandEnvelope> Pending;
        uint64 Sequence = 1;
        float Peak = 0.f;
        bool bImpact = false;
        const auto Step = [&]()
        {
            if (!battle::Step(World, Pending, {}, Nav))
                return false;
            Peak = FMath::Max(Peak, Horse->charge_runup_m);
            for (const auto& Event : World.events)
                if (Event.kind == battle::EventKind::CavalryImpact && Event.regiment == Target->id &&
                    Event.source != Officer && std::ranges::find(Horse->units, Event.source) != Horse->units.end())
                    bImpact = true;
            Progress.Update(World, false, {}, Pending);
            Pending.clear();
            return true;
        };
        const auto Until = [&](auto Reached, const TCHAR* Goal, int32 Steps = 500)
        {
            for (int32 I = 0; I < Steps && !Reached() && World.outcome == battle::BattleOutcome::Running; ++I)
                if (!Step())
                    return false;
            return TestTrue(FString::Printf(TEXT("%s retry %d tick %llu x %.1f yaw %.1f peak %.2f impact %d melee %d phase %d order %d/%d %s"),
                Goal, bRetry, World.tick, Horse->pose.position.x, Horse->pose.yaw, Peak, bImpact, Horse->melee_engaged,
                int(Horse->cavalry_phase), Horse->order ? int(Horse->order->type) : -1,
                Horse->order ? int(Horse->order->status) : -1, *Progress.Status(World).ToString()), Reached());
        };
        const auto Order = [&](ERegimentPlayerOrder Action)
        {
            const auto Notice = RegimentOfficerOrders::QueueOrder(World, Nav, Horse->id, Action,
                Target->pose.position, Pending, Sequence);
            return TestTrue(Notice.ToString(), !Pending.empty()) && Step();
        };
        if (!Until([&] { return World.tick >= 600; }, TEXT("A late start remains possible"), 620))
            return false;
        if (bRetry)
        {
            const auto Approach = Target->pose.position - battle::Vec3{3.5f, 0.f, 0.f};
            const auto Plan = RegimentOfficerOrders::PreviewManeuver(World, Nav, Horse->id, Approach, {}, false);
            RegimentOfficerOrders::QueueManeuver(World, Plan, battle::OrderType::MoveTo,
                battle::MovementPace::March, Pending, Sequence, Nav);
            if (!Until([&] { return battle::Distance(Horse->pose.position, Approach) < .1f; }, TEXT("Walk too close")) ||
                !Order(ERegimentPlayerOrder::MeleeAssault) ||
                !Until([&] { return Horse->melee_engaged; }, TEXT("Ordinary contact without enough room")))
                return false;
            TestTrue(TEXT("Ordinary melee gives no credit"), Peak < 5.5f && !bImpact && !Progress.AwaitingTutorialReport());
            if (!Order(ERegimentPlayerOrder::Withdraw) ||
                !Until([&] { return !Horse->melee_engaged && battle::Distance(Horse->pose.position,
                    Target->pose.position) > 13.f && battle::Forward(Horse->pose.yaw).x >= .999f; },
                    TEXT("Regain space and turn the front toward the enemy after failed contact")))
                return false;
            TestFalse(TEXT("Withdrawing after a miss does not finish the drill"), Progress.AwaitingTutorialReport());
        }
        if (!Order(ERegimentPlayerOrder::MeleeAssault) ||
            !Until([&] { return bImpact; }, TEXT("A targeted run produces an actual mounted hit")) ||
            !Until([&] { return Horse->melee_engaged; }, TEXT("The front is in contact")))
            return false;
        TestTrue(TEXT("Real momentum and impact precede the withdrawal"), Peak >= 5.5f && !Progress.AwaitingTutorialReport());
        if (!Order(ERegimentPlayerOrder::Withdraw))
            return false;
        if (bRetry)
        {
            Pending.push_back({World.tick, Sequence++, {.kind = battle::CommandKind::ReleaseControl, .unit = Officer}});
            if (!Step() || !TestTrue(TEXT("Leaving early is not a report acknowledgment"), !World.controlled &&
                World.outcome == battle::BattleOutcome::Running))
                return false;
        }
        if (!Until([&] { return Progress.AwaitingTutorialReport(); }, TEXT("Withdraw and reform before review")))
            return false;
        TestTrue(TEXT("A reformed regiment clears melee and awaits acknowledgment"),
            !Horse->melee_engaged && Horse->cavalry_phase == battle::CavalryPhase::None &&
            World.outcome == battle::BattleOutcome::Running);
        if (bRetry && (battle::AcquireControl(World, Officer) != battle::Status::Ok || !Step()))
            return false;
        Pending.push_back({World.tick, Sequence++, {.kind = battle::CommandKind::ReleaseControl, .unit = Officer}});
        if (!Step() || !TestTrue(TEXT("G completes the normal report"),
            World.outcome == battle::BattleOutcome::Victory && World.winner_team == 0))
            return false;
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTutorialCavalryTest, "RegimentBattle.Tutorials.Cavalry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTutorialCavalryTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!RegimentMissionTutorial::Load(ERegimentTutorial::Cavalry, Preset))
        return false;
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart), 42);
    if (!TestTrue(TEXT("The cavalry and the reserve deploy"), bool(Created)))
        return false;
    auto& World = Created.value;
    FRegimentMissionProgress Progress(Preset, World);
    auto Nav = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
    std::vector<battle::CommandEnvelope> Pending;
    uint64 Sequence = 1;
    const auto Step = [&]
    {
        const auto Stepped = battle::Step(World, Pending, {}, Nav);
        Pending.clear();
        if (!Stepped)
            return false;
        Progress.Update(World);
        return true;
    };
    const auto Plot = [&](battle::RegimentId Id, battle::OrderType Type, battle::Vec3 Destination)
    {
        const auto Route = RegimentOfficerOrders::PreviewManeuver(
            World, Nav, Id, Destination, {}, false, Type == battle::OrderType::FallBack);
        const auto Notice = RegimentOfficerOrders::QueueManeuver(
            World, Route, Type, battle::MovementPace::March, Pending, Sequence, Nav);
        return TestTrue(Notice.ToString(), !Pending.empty()) && Step();
    };
    const auto Order = [&](battle::RegimentId Id, ERegimentPlayerOrder Action, std::optional<battle::Vec3> Point = {})
    {
        const auto Notice = RegimentOfficerOrders::QueueOrder(World, Nav, Id, Action, Point, Pending, Sequence);
        return TestTrue(Notice.ToString(), !Pending.empty()) && Step();
    };
    const auto* Horse = battle::FindRegiment(World, {1});
    const auto* Reserve = battle::FindRegiment(World, {2});
    if (!Horse || !Reserve ||
        battle::AcquireControl(World, RegimentOfficerOrders::FindOfficer(World, 1)) != battle::Status::Ok || !Step())
        return false;

    for (int32 Maneuver = 0; Maneuver < 2; ++Maneuver)
    {
        const auto Mark = Progress.TutorialMarker();
        if (!TestTrue(TEXT("The cavalry maneuver has a checkpoint"), Mark.has_value()) ||
            !Plot(Horse->id, battle::OrderType::MoveTo, Mark->center))
            return false;
        for (int32 Tick = 0; Tick < 330 && Progress.TutorialMarker() &&
            Progress.TutorialMarker()->center == Mark->center; ++Tick)
        {
            if (!Step())
                return false;
        }
        if (!TestTrue(FString::Printf(TEXT("The actual mounted formation reaches checkpoint %d (%.1f %.1f), at %.1f %.1f, alive %d, order %d, panic %d, officer %llu"),
                Maneuver, Mark->center.x, Mark->center.y, Horse->pose.position.x, Horse->pose.position.y, int(Horse->units.size()), Horse->order ? int(Horse->order->type) : -1, int(Horse->panic), World.controlled.value),
            Progress.TutorialMarker() && Progress.TutorialMarker()->center != Mark->center &&
            battle::Distance(Horse->pose.position, Mark->center) <= Mark->radius_m))
            return false;
        TestTrue(TEXT("The infantry waits while cavalry maneuvers"), Progress.AwaitsReserveRelease(Reserve->id));
        if (Maneuver == 0)
        {
            const auto* FlankOpponent = battle::FindRegiment(World, {MissionRegimentsPerTeam + 1});
            const auto FlankTarget = Progress.TutorialMarker();
            if (!TestTrue(TEXT("Reaching the flank opens an attack, not a rear maneuver"),
                FlankOpponent && FlankTarget && FlankTarget->center == FlankOpponent->pose.position))
                return false;
            if (!Order(Horse->id, ERegimentPlayerOrder::MeleeAssault, FlankTarget->center))
                return false;
            const auto BeforeAttack = Horse->pose.position;
            for (int32 Tick = 0; Tick < 105 && Progress.TutorialMarker() &&
                Progress.TutorialMarker()->center == FlankTarget->center; ++Tick)
                if (!Step())
                    return false;
            if (!TestTrue(TEXT("The player attack is delivered on the flank before the route opens to the rear"),
                Progress.TutorialMarker() && Progress.TutorialMarker()->center != FlankTarget->center &&
                Horse->order && Horse->order->type == battle::OrderType::MeleeAssault &&
                Horse->order->target_regiment == FlankOpponent->id &&
                Horse->order->priority == battle::PlayerOrderPriority &&
                battle::Distance(Horse->pose.position, BeforeAttack) >= 2.5f && !Horse->melee_engaged))
                return false;
        }
    }

    const auto Enemy = Progress.TutorialMarker();
    if (!Enemy || !Order(Horse->id, ERegimentPlayerOrder::MeleeAssault, Enemy->center))
        return false;
    for (int32 Tick = 0; Tick < 420 && Progress.TutorialMarker() &&
        Progress.TutorialMarker()->center == Enemy->center; ++Tick)
        if (!Step())
            return false;
    const auto Retreat = Progress.TutorialMarker();
    if (!TestTrue(TEXT("A rear attack creates an exit instruction"),
        Retreat && Retreat->center != Enemy->center))
        return false;
    if (Horse->melee_engaged ? !Order(Horse->id, ERegimentPlayerOrder::Withdraw)
                            : !Plot(Horse->id, battle::OrderType::FallBack, Retreat->center))
        return false;
    for (int32 Tick = 0; Tick < 1050 && Progress.AwaitsReserveRelease(Reserve->id); ++Tick)
        if (!Step())
            return false;

    if (!TestTrue(TEXT("The routed cavalry is removed by simulation before reserve release"),
        !Progress.AwaitsReserveRelease(Reserve->id) && Horse->units.empty() && !World.controlled))
        return false;
    if (battle::AcquireControl(World, RegimentOfficerOrders::FindOfficer(World, 2)) != battle::Status::Ok ||
        !Step() || !Order(Reserve->id, ERegimentPlayerOrder::Line) ||
        !Order(Reserve->id, ERegimentPlayerOrder::Hold))
        return false;
    for (int32 Tick = 0; Tick < 350 && World.outcome == battle::BattleOutcome::Running; ++Tick)
        if (!Step())
            return false;
    TestTrue(TEXT("The reserve formation fires and completes the exercise"),
        World.outcome == battle::BattleOutcome::Victory && World.winner_team == 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTutorialCommandTest, "RegimentBattle.Tutorials.Command",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTutorialCommandTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!RegimentMissionTutorial::Load(ERegimentTutorial::Command, Preset))
        return false;
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart), 42);
    if (!TestTrue(TEXT("The command hierarchy deploys"), bool(Created) && Created.value.command_state.has_value()))
        return false;
    auto& World = Created.value;
    FRegimentMissionProgress Progress(Preset, World);
    const auto& Hierarchy = World.command_state->hierarchy;
    const auto FindNode = [&](battle::command::Level Level)
    {
        return std::ranges::find_if(Hierarchy.nodes, [Level](const auto& Node)
        { return Node.level == Level && Node.team == 0; });
    };
    const auto Group = FindNode(battle::command::Level::Group);
    const auto Army = FindNode(battle::command::Level::Army);
    if (!TestTrue(TEXT("The blue army and a subordinate group have officers"),
        Group != Hierarchy.nodes.end() && Army != Hierarchy.nodes.end()))
        return false;
    const auto GroupSkill = std::ranges::find(Hierarchy.officers, Group->commander,
        &battle::command::OfficerProfile::officer);
    TestTrue(TEXT("The group panel has authored skill and trait data"), GroupSkill != Hierarchy.officers.end() &&
        GroupSkill->tactical_skill > 0.f && GroupSkill->discipline > 0.f);

    if (battle::AcquireControl(World, RegimentOfficerOrders::FindOfficer(World, Group->id.value)) != battle::Status::Ok)
        return false;
    auto Nav = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
    std::vector<battle::CommandEnvelope> Pending;
    uint64 Sequence = 1;
    bool bPanel = false;
    const auto Step = [&]
    {
        const auto Stepped = battle::Step(World, Pending, {}, Nav);
        Pending.clear();
        if (!Stepped)
            return false;
        Progress.Update(World, bPanel);
        return true;
    };
    if (!Step())
        return false;
    const auto OpenGroup = Progress.Status(World).ToString();
    bPanel = true;
    if (!Step() || !TestTrue(TEXT("Opening the group panel enables its practical order"),
        Progress.Status(World).ToString() != OpenGroup))
        return false;
    const battle::RegimentId Selected{Group->children.front().value};
    const auto Local = RegimentOfficerOrders::HoldRecipients(World, Selected, false);
    if (!TestTrue(TEXT("Group holding order has two real recipients"), Local.size() >= 2))
        return false;
    for (const auto Id : Local)
        RegimentOfficerOrders::QueueOrder(World, Nav, Id, ERegimentPlayerOrder::Hold, {}, Pending, Sequence);
    const auto GroupInstruction = Progress.Status(World).ToString();
    for (int32 Tick = 0; Tick < 45 && Progress.Status(World).ToString() == GroupInstruction; ++Tick)
        if (!Step())
            return false;
    if (!TestTrue(TEXT("Actual regiment order delivery unlocks army command"), Progress.Status(World).ToString() != GroupInstruction))
        return false;

    bPanel = false;
    if (battle::AcquireControl(World, RegimentOfficerOrders::FindOfficer(World, Army->id.value)) != battle::Status::Ok ||
        !Step())
        return false;
    bPanel = true;
    if (!Step())
        return false;
    const auto Wing = RegimentOfficerOrders::HoldRecipients(World, Selected, true);
    if (!TestTrue(TEXT("Army holding order uses the actual courier channel"),
        RegimentOfficerOrders::QueueStaffHold(World, Wing, Pending, Sequence).has_value()))
        return false;
    for (int32 Tick = 0; Tick < 550 && World.outcome == battle::BattleOutcome::Running; ++Tick)
        if (!Step())
            return false;
    TestTrue(TEXT("Delivery of the army order completes the lesson"),
        World.outcome == battle::BattleOutcome::Victory && World.winner_team == 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTutorialTacticalCommandTest, "RegimentBattle.Tutorials.TacticalCommand",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTutorialTacticalCommandTest::RunTest(const FString&)
{
    using T = ERegimentTutorial;
    using namespace battle::command;
    const std::pair<T, bool> Exercises[] = {
        {T::TacticalFront, true}, {T::TacticalReserve, true}, {T::TacticalContact, true},
        {T::TacticalPassage, true}, {T::TacticalReserve, false},
    };
    for (const auto [Lesson, bDesignateReserve] : Exercises)
    {
        FMissionPreset Preset;
        if (!TestTrue(TEXT("The tactical exercise is selectable"), RegimentMissionTutorial::Load(Lesson, Preset)))
            return false;
        auto Created = battle::CreateWorld(BuildPresetBattle(Preset, MakeMissionOpening(Preset),
            EMissionDeployment::AuthoredStart), 42);
        if (!TestTrue(Preset.Name + TEXT(" enables tactical command in its live scenario"),
            bool(Created) && Created.value.scenario.rules.tactical_command && Created.value.command_state.has_value()))
            return false;
        auto& World = Created.value;
        FRegimentMissionProgress Progress(Preset, World);
        auto Nav = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
        const auto ExpectedLevel = Lesson == T::TacticalFront ? Level::Army :
            Lesson == T::TacticalReserve ? Level::Group : Level::Regiment;
        const auto& Nodes = World.command_state->hierarchy.nodes;
        const auto Node = std::ranges::find_if(Nodes, [ExpectedLevel](const auto& Entry)
        { return Entry.level == ExpectedLevel && Entry.team == 0; });
        if (!TestTrue(Preset.Name + TEXT(" has the prescribed officer"), Node != Nodes.end()))
            return false;
        const auto Officer = RegimentOfficerOrders::FindOfficer(World, Node->id.value);
        if (!TestTrue(Preset.Name + TEXT(" permits possession"),
            battle::AcquireControl(World, Officer) == battle::Status::Ok))
            return false;

        std::vector<battle::CommandEnvelope> Pending;
        uint64 Sequence = 1;
        const auto Step = [&]
        {
            if (!battle::Step(World, Pending, {}, Nav))
                return false;
            Progress.Update(World, false, {}, Pending);
            Pending.clear();
            return true;
        };
        for (int32 Tick = 0; Tick < 70 && World.outcome == battle::BattleOutcome::Running; ++Tick)
            if (!Step())
                return false;
        TestTrue(Preset.Name + TEXT(" remains active when the player only waits"), World.outcome == battle::BattleOutcome::Running);
        if (Lesson == T::TacticalFront || Lesson == T::TacticalReserve)
        {
            FrontOrder Front;
            Front.defend = Lesson == T::TacticalFront;
            Front.vertices = {{-13.f, -11.f, 0.f}, {-13.f, 11.f, 0.f}};
            Front.enemy_side = FrontSide::Right;
            if (!Front.defend)
            {
                Front.arrows.push_back({0, {3.f, 0.f, 0.f}});
                if (bDesignateReserve)
                {
                    Front.reserve_regiments.push_back({2});
                    Front.reserve_area = battle::Vec3{-26.f, 11.f, 0.f};
                }
            }
            const auto Order = MakeFrontOrder(World, Officer, Front);
            if (!TestTrue(Preset.Name + TEXT(" accepts a player front draft"), Order.has_value()))
                return false;
            Pending.push_back({World.tick, Sequence++, *Order});
        }
        else if (Lesson == T::TacticalContact)
        {
            const auto* Target = battle::FindRegiment(World, {MissionRegimentsPerTeam + 1});
            if (!TestNotNull(TEXT("The contact lesson has a target"), Target))
                return false;
            RegimentOfficerOrders::QueueOrder(World, Nav, {1}, ERegimentPlayerOrder::MeleeAssault,
                Target->pose.position, Pending, Sequence, {}, Target->id);
        }
        else
        {
            const auto Goal = Progress.TutorialMarker();
            if (!TestTrue(TEXT("The passage lesson marks the assembly point"), Goal.has_value()))
                return false;
            const auto Point = Goal->center;
            const battle::RegimentId Recipient{1};
            const auto Routes = RegimentOfficerOrders::PreviewManeuver(World, Nav, Recipient,
                Point + battle::Vec3{0.f, -3.f, 0.f}, Point + battle::Vec3{0.f, 3.f, 0.f}, false, false, {}, true);
            RegimentOfficerOrders::QueueManeuver(World, Routes, battle::OrderType::MoveTo, battle::MovementPace::March,
                Pending, Sequence, Nav);
        }
        if (!TestTrue(Preset.Name + TEXT(" queues a live command"), !Pending.empty()) || !Step())
            return false;
        TestTrue(Preset.Name + TEXT(" does not finish at issue time"), World.outcome == battle::BattleOutcome::Running);
        TArray<FString> MovementLog;
        const auto* Lead = battle::FindRegiment(World, {1});
        battle::OrderId LastMove;
        for (int32 Tick = 0; Tick < 800 && World.outcome == battle::BattleOutcome::Running; ++Tick)
        {
            if (!Step())
                return false;
            if (Lesson != T::TacticalReserve || !Lead || !Lead->order)
                continue;
            if (Lead->order->id != LastMove)
            {
                LastMove = Lead->order->id;
                MovementLog.Add(FString::Printf(TEXT("tick %llu order %llu type %d point (%.2f,%.2f) at (%.2f,%.2f)"),
                    static_cast<unsigned long long>(World.tick), static_cast<unsigned long long>(LastMove.value),
                    int(Lead->order->type), Lead->order->point.x, Lead->order->point.y,
                    Lead->pose.position.x, Lead->pose.position.y));
            }
        }
        if (!bDesignateReserve)
        {
            TestTrue(TEXT("A live group push without a designated reserve cannot finish reserve practice"),
                World.outcome == battle::BattleOutcome::Running);
            continue;
        }
        const bool bCompleted = World.outcome == battle::BattleOutcome::Victory && World.winner_team == 0;
        if (!bCompleted && Lesson == T::TacticalReserve)
        {
            for (const auto& Entry : MovementLog)
                AddInfo(Entry);
            for (const auto& Event : World.events)
                if (Event.regiment == battle::RegimentId{1} && Event.kind == battle::EventKind::DecisionTrace)
                    AddInfo(FString::Printf(TEXT("Last lead decision: %s"), UTF8_TO_TCHAR(Event.reason.c_str())));
            const auto& State = *World.command_state;
            const auto Group = std::ranges::find(State.nodes, Node->id, &NodeRuntime::node);
            const auto Front = std::ranges::find(Group->orders, Group->memory.active_task, &CommandTask::id);
            if (Front != Group->orders.end())
                for (const auto& Slot : Front->front_assignments)
                {
                    const auto* Regiment = battle::FindRegiment(World, Slot.regiment);
                    const auto Leaf = std::ranges::find(Nodes, Slot.regiment, &CommandNode::regiment);
                    const auto Runtime = std::ranges::find(State.nodes, Leaf->id, &NodeRuntime::node);
                    const auto Task = std::ranges::find(Runtime->orders, Runtime->memory.active_task, &CommandTask::id);
                    const auto Goal = Slot.advance_goal.value_or(Slot.post.position);
                    const auto Accepted = Task == Runtime->orders.end() ? battle::Vec3{} : Task->intent.objective_position;
                    const uint64 Revision = Task != Runtime->orders.end() && Task->player_revision
                        ? Task->player_revision->sequence : 0;
                    AddInfo(FString::Printf(TEXT("Reserve exercise r%llu pos (%.2f,%.2f), goal (%.2f,%.2f), ")
                        TEXT("accepted (%.2f,%.2f) revision %llu, order %llu owned %llu, panic %d, personal %d"),
                        static_cast<unsigned long long>(Slot.regiment.value), Regiment->pose.position.x,
                        Regiment->pose.position.y, Goal.x, Goal.y, Accepted.x, Accepted.y,
                        static_cast<unsigned long long>(Revision),
                        static_cast<unsigned long long>(Regiment->order ? Regiment->order->id.value : 0),
                        static_cast<unsigned long long>(Runtime->last_order_id.value),
                        int(Regiment->panic), int(battle::HasPersonalOrder(*Regiment))));
                    if (Regiment->order)
                        AddInfo(FString::Printf(TEXT("Post (%.2f,%.2f) order point (%.2f,%.2f), type %d status %d, ")
                            TEXT("ai %d waypoint %d of %d, route end (%.2f,%.2f), stalled %.2fs, opponent %llu"),
                            Slot.post.position.x, Slot.post.position.y, Regiment->order->point.x, Regiment->order->point.y,
                            int(Regiment->order->type), int(Regiment->order->status), int(Regiment->ai_action),
                            int(Regiment->waypoint), int(Regiment->route.size()),
                            Regiment->route.empty() ? 0.f : Regiment->route.back().position.x,
                            Regiment->route.empty() ? 0.f : Regiment->route.back().position.y,
                            Regiment->march_lane ? Regiment->march_lane->stalled_seconds : 0.f,
                            static_cast<unsigned long long>(Regiment->melee_opponent.value)));
                }
        }
        TestTrue(Preset.Name + TEXT(" finishes when the commanded action is carried out"), bCompleted);
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTutorialMageTest, "RegimentBattle.Tutorials.Mage",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTutorialMageTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!TestTrue(TEXT("The mage lesson loads"), RegimentMissionTutorial::Load(ERegimentTutorial::Mage, Preset)))
        return false;
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart), 42);
    if (!TestTrue(TEXT("The mage and practice squad deploy"), bool(Created)))
        return false;
    auto& World = Created.value;
    FRegimentMissionProgress Progress(Preset, World);
    const auto* Mage = battle::FindUnit(World, MissionIndividualId(0, 0));
    const auto* Targets = battle::FindRegiment(World, {MissionRegimentsPerTeam + 1});
    TestEqual(TEXT("Only the player mage is a caster"), int32(std::ranges::count_if(World.officers, [](const auto& Officer)
    { return Officer.magic_school != battle::MagicSchool::None; })), 1);
    TestFalse(TEXT("No faction rings are deployed"), std::ranges::any_of(World.officers, &battle::OfficerSpec::magic_circle));
    if (!TestNotNull(TEXT("There is a recruitable human mage"), Mage) ||
        !TestNotNull(TEXT("There is a practice squad"), Targets))
        return false;

    auto Nav = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
    uint64 Sequence = 1;
    const auto Step = [&](const battle::Command* Command = nullptr)
    {
        std::vector<battle::CommandEnvelope> Commands;
        if (Command)
            Commands.push_back({World.tick, Sequence++, *Command});
        if (!battle::Step(World, Commands, {}, Nav))
            return false;
        Progress.Update(World, false, {}, Commands);
        return true;
    };
    const auto Opening = Progress.Status(World).ToString();
    for (int32 Tick = 0; Tick < 100; ++Tick)
        if (!Step())
            return false;
    TestTrue(TEXT("Waiting on the map neither casts nor advances the lesson"), World.magic_casts.empty() &&
        Progress.Status(World).ToString() == Opening && World.outcome == battle::BattleOutcome::Running);

    if (!TestTrue(TEXT("The real mage can be possessed"), battle::AcquireControl(World, Mage->id) == battle::Status::Ok) ||
        !Step() || !TestTrue(TEXT("Possessing the mage reveals the casting target"), Progress.TutorialMarker().has_value()))
        return false;
    TestTrue(TEXT("The lesson starts on the actual fire mage"), Progress.StartsPossessed() &&
        RegimentOfficerOrders::ResolvePickerUnit(World, Progress.InitialCommander()) == Mage->id);
    // A lone mage starts with two mana. Accrue enough for a ring and a subsequent fireball.
    while (World.tick < 2 * battle::MagicCycleTicks(World))
        if (!Step())
            return false;
    const auto Wrong = RegimentTacticalSpellTarget(World, *Mage, battle::SpellKind::FireRing,
        Targets->pose.position, 0.f, 0);
    if (!TestTrue(TEXT("A different offensive spell is usable"), Wrong.has_value()) || !Step(&*Wrong))
        return false;
    bool bWrongHit = false;
    for (int32 Tick = 0; Tick < 200; ++Tick)
    {
        if (!Step())
            return false;
        bWrongHit |= std::ranges::any_of(World.events, [](const auto& Event)
        { return Event.kind == battle::EventKind::SpellResolved && Event.hit; });
    }
    TestTrue(TEXT("A real ring hit cannot replace the fireball"), bWrongHit && Progress.TutorialMarker() &&
        World.outcome == battle::BattleOutcome::Running);
    const auto Cast = RegimentTacticalSpellTarget(World, *Mage, battle::SpellKind::FireBolt,
        Targets->pose.position, 0.f, 0);
    if (!TestTrue(TEXT("Fireball can be aimed at the marked squad through the tactical spell targeting path"),
        Cast && Cast->regiment == Targets->id) || !Step(&*Cast))
        return false;
    TestTrue(TEXT("Queueing the cast still leaves the lesson running"), World.outcome == battle::BattleOutcome::Running);
    {
        auto Departed = World;
        auto Delayed = Progress;
        if (!TestTrue(TEXT("The mage can be released during windup"),
            battle::ReleaseControl(Departed, Mage->id) == battle::Status::Ok))
            return false;
        for (int32 Tick = 0; Tick < 60 && Delayed.TutorialMarker(); ++Tick)
        {
            if (!battle::Step(Departed, {}, {}, Nav))
                return false;
            Delayed.Update(Departed);
        }
        TestTrue(TEXT("Leaving in windup interrupts the fireball without granting credit"),
            !Delayed.AwaitingTutorialReport() && Departed.outcome == battle::BattleOutcome::Running &&
            std::ranges::any_of(Departed.events, [](const auto& Event)
            { return Event.kind == battle::EventKind::SpellResolved && !Event.hit && Event.reason == "spell cancelled"; }));
        if (battle::AcquireControl(Departed, Mage->id) != battle::Status::Ok)
            return false;
        Delayed.Update(Departed);
        TestTrue(TEXT("Re-entering the mage after interruption restores the marker"), Delayed.TutorialMarker().has_value());
    }
    for (int32 Tick = 0; Tick < 60 && Progress.TutorialMarker(); ++Tick)
        if (!Step())
            return false;
    TestTrue(TEXT("Only a resolved fireball opens the review"), World.outcome == battle::BattleOutcome::Running &&
        !Progress.TutorialMarker() && std::ranges::any_of(World.events, [Mage](const auto& Event)
        { return Event.kind == battle::EventKind::SpellResolved && Event.source == Mage->id && Event.hit; }));
    const battle::Command Release{.kind = battle::CommandKind::ReleaseControl, .unit = Mage->id};
    TestTrue(TEXT("Leaving the mage after success ends the lesson"), Step(&Release) &&
        World.outcome == battle::BattleOutcome::Victory && World.winner_team == 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTutorialDragonTest, "RegimentBattle.Tutorials.Dragon",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTutorialDragonTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!TestTrue(TEXT("The dragon lesson loads"), RegimentMissionTutorial::Load(ERegimentTutorial::Dragon, Preset)))
        return false;
    // Recreate the reserve-first case even if the authored lesson contains only marked targets.
    auto& Extra = Preset.Roster[MissionRegimentsPerTeam + 1];
    Extra = FMissionRosterEntry{8, 0};
    Extra.StartX = 32.f;
    Extra.StartY = 24.f;
    Extra.Group = 2;
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart), 42);
    if (!TestTrue(TEXT("The dragon and practice squad deploy"), bool(Created)))
        return false;
    auto& World = Created.value;
    FRegimentMissionProgress Progress(Preset, World);
    const auto Dragon = std::ranges::find_if(World.units, [](const auto& Unit) { return Unit.dragon_body_wound_limit > 0; });
    const auto* Targets = battle::FindRegiment(World, {MissionRegimentsPerTeam + 1});
    if (!TestTrue(TEXT("The lesson fields a real dragon"), Dragon != World.units.end()) ||
        !TestNotNull(TEXT("There is a practice squad"), Targets))
        return false;

    auto Nav = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
    uint64 Sequence = 1;
    const auto Step = [&](const battle::Command* Command = nullptr)
    {
        std::vector<battle::CommandEnvelope> Commands;
        if (Command)
            Commands.push_back({World.tick, Sequence++, *Command});
        if (!battle::Step(World, Commands, {}, Nav))
            return false;
        Progress.Update(World, false, {}, Commands);
        return true;
    };
    auto* Reserve = battle::FindRegiment(World, {MissionRegimentsPerTeam + 2});
    if (!TestNotNull(TEXT("The extra squad deploys"), Reserve))
        return false;
    // Set up a rout at the boundary. The simulation removes the fleeing regiment.
    Reserve->pose.position.x = Preset.Field.HalfWidth();
    Reserve->morale = 0.f;
    Reserve->cannot_rally = true;
    const auto Ammo = Dragon->ammunition_remaining;
    for (int32 Tick = 0; Tick < 80; ++Tick)
        if (!Step())
            return false;
    TestTrue(TEXT("The unmanned dragon waits on the ground with its breaths available"),
        Dragon->pose.position.z == 0.f && Dragon->ammunition_remaining == Ammo &&
        World.outcome == battle::BattleOutcome::Running);
    if (!TestTrue(TEXT("The player can take control of the dragon"), battle::AcquireControl(World, Dragon->id) == battle::Status::Ok) ||
        !Step())
        return false;

    const battle::Command Early{.kind = battle::CommandKind::AttackControlledUnit, .unit = Dragon->id,
        .target = RegimentOfficerOrders::PersonalTarget(World, Dragon->pose.yaw, true)};
    for (int32 Tick = 0; Tick < 40; ++Tick)
        if (!Step(&Early))
            return false;
    TestTrue(TEXT("Breath cannot rout the targets during takeoff training"),
        Early.target && Dragon->ammunition_remaining == Ammo);
    battle::Command Altitude;
    Altitude.kind = battle::CommandKind::SetFlightAltitude;
    Altitude.unit = Dragon->id;
    Altitude.regiment = Dragon->regiment;
    Altitude.flight_altitude = battle::FlightAltitude::Low;
    if (!Step(&Altitude))
        return false;
    for (int32 Tick = 0; Tick < 40 && Dragon->pose.position.z < battle::FlightHeight(battle::FlightAltitude::Low); ++Tick)
        if (!Step())
            return false;
    const auto Mark = Progress.TutorialMarker();
    if (!TestTrue(TEXT("Actually climbing unlocks the flight waypoint"), Mark &&
        Dragon->pose.position.z == battle::FlightHeight(battle::FlightAltitude::Low)))
        return false;

    battle::Command Move;
    Move.kind = battle::CommandKind::MoveControlledUnit;
    Move.unit = Dragon->id;
    Move.velocity = battle::Forward(Dragon->pose.yaw) * Dragon->speed;
    for (int32 Tick = 0; Tick < 150 && Progress.TutorialMarker() &&
        Progress.TutorialMarker()->center == Mark->center; ++Tick)
        if (!Step(&Move))
            return false;
    if (!TestTrue(TEXT("Flying through the waypoint unlocks the marked targets"), Progress.TutorialMarker() &&
        Progress.TutorialMarker()->center == Targets->pose.position))
        return false;
    TestTrue(TEXT("Flying alone does not complete the lesson"), World.outcome == battle::BattleOutcome::Running);

    auto& Bindings = RegimentOfficerSettings();
    TGuardValue<FRegimentOfficerSettings> ResetBindings(Bindings, FRegimentOfficerSettings{});
    using Action = ERegimentOfficerInputAction;
    if (!TestTrue(TEXT("The two dragon actions can be remapped"),
        Bindings.Bind(Action::Parry, EKeys::Z) && Bindings.Bind(Action::Attack, EKeys::X)))
        return false;
    const auto Guidance = Progress.Status(World).ToString();
    TestTrue(TEXT("The breath uses a press and sustained attacks use the other binding"),
        Guidance.Contains(TEXT("нажмите Z")) && Guidance.Contains(TEXT("удерживайте X")));

    Move.velocity = {};
    if (!Step(&Move))
        return false;
    if (!TestTrue(TEXT("Reserve flees before the marked squad is attacked"), Reserve->units.empty()))
        return false;
    battle::Command Attack;
    Attack.kind = battle::CommandKind::AttackControlledUnit;
    Attack.unit = Dragon->id;
    Attack.target = RegimentOfficerOrders::PersonalTarget(World, Dragon->pose.yaw);
    if (!TestTrue(TEXT("Direct aim can select a target at the real breath range"), bool(Attack.target)) || !Step(&Attack))
        return false;
    for (int32 Tick = 0; Tick < 60 && Dragon->ammunition_remaining == Ammo; ++Tick)
        if (!Step())
            return false;
    if (!TestTrue(TEXT("Launching a breath is not a hit"), Dragon->ammunition_remaining < Ammo &&
        Progress.TutorialMarker() && World.outcome == battle::BattleOutcome::Running && !World.attacks.empty()))
        return false;
    const auto Breath = World.attacks.front();
    auto Probe = Progress;
    auto Copy = World;
    battle::BattleEvent Impact{.tick = World.tick, .kind = battle::EventKind::Hit, .source = Dragon->id,
        .target = Breath.target, .regiment = Targets->id, .amount = 1.f, .projectile = true, .cause = Breath.id};
    for (int32 Fault = 0; Fault < 6; ++Fault)
    {
        auto Invalid = Impact;
        if (Fault == 0) Invalid.projectile = false;
        if (Fault == 1) Invalid.amount = 0.f;
        if (Fault == 2) Invalid.source = Breath.target;
        if (Fault == 3) Invalid.target = Dragon->id;
        if (Fault == 4) Invalid.cause = {};
        if (Fault == 5) Invalid.kind = battle::EventKind::Miss;
        Copy.events = {Invalid};
        Probe.Update(Copy);
        TestTrue(TEXT("A claw, deflection, wrong source, target or cause, or miss earns no credit"),
            Probe.TutorialMarker().has_value() && Copy.outcome == battle::BattleOutcome::Running);
    }
    bool bHit = false;
    for (int32 Tick = 0; Tick < 300 && Progress.TutorialMarker(); ++Tick)
    {
        if (!Step(&Attack))
            return false;
        bHit |= std::ranges::any_of(World.events, [&](const auto& Event)
        {
            return Event.kind == battle::EventKind::Hit && Event.projectile && Event.source == Dragon->id &&
                Event.regiment == Targets->id && Event.amount > 0.f && Event.cause;
        });
        if (!bHit && !TestTrue(TEXT("Only real damage clears the marker"), Progress.TutorialMarker().has_value()))
            return false;
    }
    TestTrue(TEXT("A damaging breath opens review"), bHit && !Progress.TutorialMarker() && Progress.AwaitingTutorialReport());
    for (int32 Tick = 0; Tick < 600 && World.outcome == battle::BattleOutcome::Running; ++Tick)
        if (!Step(&Attack))
            return false;
    TestTrue(TEXT("Both enemy squads have now left the battlefield"), Targets->units.empty() && Reserve->units.empty());
    TestTrue(TEXT("Holding attack or the target regiment routing cannot dismiss review"),
        World.outcome == battle::BattleOutcome::Running && Progress.AwaitingTutorialReport());
    const battle::Command Release{.kind = battle::CommandKind::ReleaseControl, .unit = Dragon->id};
    TestTrue(TEXT("The player leaves the dragon to reach the report"), Step(&Release) &&
        World.outcome == battle::BattleOutcome::Victory && World.winner_team == 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentTutorialHeroismTest, "RegimentBattle.Tutorials.Heroism",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentTutorialHeroismTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!TestTrue(TEXT("Startup lesson 7 loads"), RegimentMissionTutorial::Load(ERegimentTutorial(7), Preset)))
        return false;
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart), 42);
    if (!TestTrue(TEXT("The shield lines deploy"), bool(Created)))
        return false;
    auto& World = Created.value;
    FRegimentMissionProgress Progress(Preset, World);
    auto Nav = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
    const auto Officer = RegimentOfficerOrders::ResolvePickerUnit(World, Progress.InitialCommander());
    const auto* Lead = battle::FindRegiment(World, {1});
    const auto* Ally = battle::FindRegiment(World, {2});
    if (!TestTrue(TEXT("The commander starts beside two ancient lines"), Progress.StartsPossessed() &&
        World.scenario.rules.hero_era == battle::HeroEra::Ancient && Lead && Ally &&
        battle::AcquireControl(World, Officer) == battle::Status::Ok))
        return false;
    uint64 Sequence = 1;
    const auto Step = [&](bool bOpen = false, const battle::Command* Command = nullptr)
    {
        std::vector<battle::CommandEnvelope> Commands;
        if (Command)
            Commands.push_back({World.tick, Sequence++, *Command});
        if (!battle::Step(World, Commands, {}, Nav))
            return false;
        Progress.Update(World, bOpen, {}, Commands);
        return true;
    };
    // Start promptly while both lines still have morale to recover.
    if (!Step())
        return false;
    const auto Opening = Progress.Status(World).ToString();
    if (!TestTrue(TEXT("Inspecting presence unlocks the voice exercise"), Step(true) &&
        battle::InspectOfficerPresence(World, Lead->id).influence > 0.f &&
        Opening != Progress.Status(World).ToString()))
        return false;
    const auto BeforeOrder = Progress.Status(World).ToString();
    const battle::Command Hold{.kind = battle::CommandKind::OfficerOrder, .regiment = Lead->id, .unit = Officer,
        .officer_order = battle::OfficerOrderAction::HoldFormation};
    if (!Step(false, &Hold))
        return false;
    if (!TestTrue(TEXT("The command reaches the selected line"),
        Lead->officer_order.issuer == Officer && Lead->officer_order.action == Hold.officer_order &&
        Progress.Status(World).ToString() != BeforeOrder))
        return false;
    for (int32 Tick = 0; Tick < 18; ++Tick)
        if (!Step())
            return false;
    const auto Waiting = Progress.Status(World).ToString();
    const auto BeforeMorale = Ally->morale;
    const auto BeforeLead = Lead->morale;
    auto Probe = Progress;
    if (!Step())
        return false;
    if (!TestTrue(TEXT("The real pair earns Shield Line after one second"),
        Lead->hero.push_until == World.tick + 80 && Ally->hero.push_until == World.tick + 80 &&
        Ally->morale > BeforeMorale + .07f && Lead->morale > BeforeLead + .07f &&
        Progress.Status(World).ToString() != Waiting && World.outcome == battle::BattleOutcome::Running))
        return false;
    auto Deed = std::ranges::find(World.events, battle::HeroicDeed::ShieldLine, &battle::BattleEvent::deed);
    if (!TestTrue(TEXT("The officer supports the other regiment"), Deed != World.events.end() &&
        Deed->source == Officer && Deed->regiment == Ally->id))
        return false;
    for (int32 Fault = 0; Fault < 5; ++Fault)
    {
        auto Invalid = World;
        auto Event = *Deed;
        if (Fault == 0) Event.deed = battle::HeroicDeed::FirstOnWall;
        if (Fault == 1) Event.source = {};
        if (Fault == 2) Event.regiment = Lead->id;
        if (Fault == 3) Event.tick = 0;
        if (Fault == 4) battle::FindRegiment(Invalid, Ally->id)->hero.push_until = 0;
        Invalid.events = {Event};
        auto Attempt = Probe;
        Attempt.Update(Invalid);
        TestTrue(TEXT("Unrelated or ineffective deeds cannot earn credit"), Attempt.Status(Invalid).ToString() == Waiting);
    }
    for (int32 Tick = 0; Tick < 300; ++Tick)
        if (!Step())
            return false;
    const battle::Command Release{.kind = battle::CommandKind::ReleaseControl, .unit = Officer};
    TestTrue(TEXT("The debrief waits even after support expires"), World.outcome == battle::BattleOutcome::Running &&
        Step(false, &Release) && World.outcome == battle::BattleOutcome::Victory && World.winner_team == 0);
    return true;
}
#endif
