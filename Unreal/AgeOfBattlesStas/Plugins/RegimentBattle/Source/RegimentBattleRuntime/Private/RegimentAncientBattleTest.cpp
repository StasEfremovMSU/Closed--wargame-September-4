#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentEraCatalog.h"
#include "RegimentGameModules.h"
#include "RegimentOfficerOrders.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/FortressSiege.h"
#include "RegimentMissionScenario.h"
#include "battle/Simulation.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAncientBattleTest, "RegimentBattle.Eras.AncientPlatformBattle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAncientBattleTest::RunTest(const FString& Parameters)
{
    using battle::BattlePlatform;
    const auto* Era = RegimentEraCatalog::Find(TEXT("ancient"));
    if (!TestNotNull(TEXT("Ancient era is installed"), Era))
        return false;

    FMissionPreset Preset;
    RegimentMissionPresets::ApplyEra(Preset, *Era);
    Preset.Era.BlueFaction = TEXT("persia");
    Preset.Era.OrangeFaction = TEXT("carthage");
    Preset.Terrain = battle::MarchTerrain::OpenField;
    Preset.bDirectDeployment = true;
    Preset.Field = {160, 120};

    for (auto& Entry : Preset.Roster)
        Entry.bEnabled = false;
    constexpr BattlePlatform Platforms[] = {BattlePlatform::IndianElephant, BattlePlatform::ScythedChariot,
        BattlePlatform::Catapult, BattlePlatform::Ballista, BattlePlatform::AfricanElephant};
    constexpr int32 Slots[] = {0, 1, 2, 3, MissionRegimentsPerTeam};
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Platforms); ++Index)
    {
        auto& Entry = Preset.Roster[Slots[Index]];
        Entry.bEnabled = true;
        Entry.Platform = Platforms[Index];
        Entry.PlatformCount = 2;
        Entry.StartX = Index == 4 ? 20.f : -20.f;
        Entry.StartY = -24.f + Index * 14.f;
    }
    constexpr int32 InfantrySlot = MissionRegimentsPerTeam + 1;
    Preset.Roster[InfantrySlot] = FMissionRosterEntry(15, 3, 6);
    Preset.Roster[InfantrySlot].StartX = 18.f;
    Preset.Roster[InfantrySlot].StartY = 2.f;

    const int32 BaseCount = MissionFigureCount(Preset.Roster, true);
    for (const int32 FigureTarget : {0, BaseCount + 30})
    {
        Preset.FigureTarget = FigureTarget;
        const auto Formation = MakeMissionOpening(Preset.Roster, Preset.Terrain, Preset.Field, FigureTarget);
        const auto Scenario = BuildPresetBattle(Preset, Formation, EMissionDeployment::AuthoredStart);
        if (!TestEqual(TEXT("Scenario has exactly the requested head count"),
                int32(Scenario.units.size()), FigureTarget ? FigureTarget : BaseCount))
            continue;

        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Platforms); ++Index)
        {
            const auto RegimentId = battle::RegimentId{uint64(Slots[Index] + 1)};
            int32 EngineCount = 0;
            int32 StaffCount = 0;
            for (const auto& Unit : Scenario.units)
            {
                if (Unit.regiment != RegimentId)
                    continue;
                if (Unit.platform == BattlePlatform::None)
                {
                    ++StaffCount;
                    TestFalse(TEXT("Command staff in platform detachments keep ordinary weapons"), Unit.archer);
                    continue;
                }
                ++EngineCount;
                TestTrue(TEXT("The chosen specialist reaches BattleCore"), Unit.platform == Platforms[Index]);
                if (Unit.platform == BattlePlatform::Catapult || Unit.platform == BattlePlatform::Ballista)
                {
                    TestTrue(TEXT("Artillery uses the projectile path"), Unit.archer);
                    const bool bCatapult = Unit.platform == BattlePlatform::Catapult;
                    TestEqual(TEXT("The engine receives rulebook ammunition"), Unit.ammunition, bCatapult ? 12u : 14u);
                    TestEqual(TEXT("The engine receives the correct range"), Unit.weapon.range, bCatapult ? 40.f : 30.f);
                }
            }
            TestEqual(TEXT("Scaling preserves each specialist count"), EngineCount, 2);
            const bool bArtillery = battle::IsSiegeEngine(Platforms[Index]);
            TestEqual(TEXT("Artillery retains its commander and musician, and other platforms retain all three"),
                StaffCount, bArtillery ? 2 : MissionCommandStaffCount);
            if (bArtillery)
            {
                using namespace battle::command;
                const auto& Support = Scenario.command_setup->hierarchy.support;
                const auto HasDuty = [&](SupportDuty Duty)
                {
                    return std::ranges::any_of(Support, [&](const auto& Assignment)
                    {
                        return Assignment.command.value == RegimentId.value && Assignment.duty == Duty;
                    });
                };
                TestTrue(TEXT("Artillery has a musician"), HasDuty(SupportDuty::Musician));
                TestFalse(TEXT("Artillery has no standard bearer"), HasDuty(SupportDuty::StandardBearer));
            }
        }

        const auto World = battle::CreateWorld(Scenario, 42);
        TestTrue(TEXT("BattleCore accepts all five platforms in the same scenario"), bool(World));
    }

    constexpr FGuid ExerciseId(0x6C326E44, 0xB6484ABB, 0x893D83EE, 0xDB4F9D6F);
    if (!TestTrue(TEXT("The Ancient specialist exercise loads"), RegimentMissionPresets::LoadBuiltIn(ExerciseId, Preset)))
        return false;
    const auto Opening = MakeMissionOpening(Preset.Roster, Preset.Terrain, Preset.Field);
    const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
    const auto Navigation = MakeMissionNavigation(Scenario.obstacles, Preset.Field);
    struct FShot
    {
        int32 PlatformIndex;
        battle::UnitId Target;
        battle::Tick DueTick;
    };
    struct FStats
    {
        int32 Launches = 0;
        int32 Hits = 0;
        int32 Kills = 0;
        float Damage = 0.f;
    };
    int32 HitsByPlatform[2]{};
    constexpr int32 ExerciseTicks = 720;
    for (const uint64 Seed : {42ull, 73ull, 101ull})
    {
        auto World = battle::CreateWorld(Scenario, Seed);
        if (!TestTrue(TEXT("The exercise starts a BattleCore battle"), bool(World)))
            return false;

        TMap<uint64, FShot> Flights;
        FStats Stats[2];
        for (int32 Tick = 0; Tick < ExerciseTicks &&
             World.value.outcome == battle::BattleOutcome::Running; ++Tick)
        {
            const auto Stepped = battle::Step(World.value, {}, {}, Navigation);
            if (!Stepped)
            {
                AddError(TEXT("The exercise failed to advance."));
                break;
            }
            for (const auto& Event : Stepped.value.events)
            {
                if (Event.kind == battle::EventKind::AttackLaunched && Event.projectile)
                {
                    const auto* Shooter = battle::FindUnit(World.value, Event.source);
                    if (!Shooter || (Shooter->platform != BattlePlatform::Catapult &&
                                     Shooter->platform != BattlePlatform::Ballista))
                        continue;
                    const bool bCatapult = Shooter->platform == BattlePlatform::Catapult;
                    const int32 Index = bCatapult ? 0 : 1;
                    TestEqual(TEXT("Catapult stones arc and ballista bolts fly straight"), Event.high_arc, bCatapult);
                    TestTrue(TEXT("Siege projectile has a flight time"), Event.due_tick > Event.tick);
                    Flights.Add(Event.id.value, FShot{Index, Event.target, Event.due_tick});
                    ++Stats[Index].Launches;
                }
                else if (const auto* Shot = Flights.Find(Event.cause.value))
                {
                    auto& Weapon = Stats[Shot->PlatformIndex];
                    if (Event.kind == battle::EventKind::Hit && Event.amount > 0.f)
                    {
                        TestTrue(TEXT("Projectile damage arrives at the recorded flight tick and target"),
                            Event.tick == Shot->DueTick && Event.target == Shot->Target);
                        ++Weapon.Hits;
                        Weapon.Damage += Event.amount;
                    }
                    else if (Event.kind == battle::EventKind::Died)
                    {
                        ++Weapon.Kills;
                    }
                }
            }
        }
        TestTrue(TEXT("The exercise catapult launches a projectile"), Stats[0].Launches > 0);
        TestTrue(TEXT("The exercise ballista launches a projectile"), Stats[1].Launches > 0);
        for (int32 Index = 0; Index < 2; ++Index)
        {
            HitsByPlatform[Index] += Stats[Index].Hits;
            AddInfo(FString::Printf(TEXT("Seed %llu %s — %d launched / %d damaging hits / %.2f damage / %d kills"),
                Seed, Index == 0 ? TEXT("catapult") : TEXT("ballista"),
                Stats[Index].Launches, Stats[Index].Hits, Stats[Index].Damage, Stats[Index].Kills));
        }
    }
    TestTrue(TEXT("The exercise catapult deals real damage"), HitsByPlatform[0] > 0);
    TestTrue(TEXT("The exercise ballista deals real damage"), HitsByPlatform[1] > 0);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAntiqueFortressTest, "RegimentBattle.Eras.AntiqueFortress",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAntiqueFortressTest::RunTest(const FString& Parameters)
{
    const auto CheckSiegeForces = [this](const battle::Scenario& Scenario, int32 AttackingTeam)
    {
        if (!TestTrue(TEXT("The siege declares its artillery command hierarchy"), Scenario.command_setup.has_value()))
            return;
        const auto& Fort = *Scenario.fortress;
        const auto Gate = battle::MarchFortressGatehouse(Fort);
        const float GateRoof = battle::MarchFortressGateWalkHeight(Fort);
        const battle::Vec3 GateCenter{.5f * (Gate.min_x + Gate.max_x), Fort.center.y, 0.f};
        const auto& Command = *Scenario.command_setup;
        int32 ArchersOnGate = 0, CatapultCount = 0, ArcherCompanies = 0, FixedBallistas = 0, MeleeRegiments = 0;
        int32 PersianFootBowmen = 0;
        TSet<uint64> ArtilleryGroups;
        TSet<FVector> FiringStations;
        std::vector<std::pair<battle::Pose, battle::FormationFootprint>> AttackerDeployments;
        for (const auto& Post : Scenario.regiments)
        {
            if (Post.wall_detachment)
                TestTrue(TEXT("Garrison post IDs are beyond player-editable roster IDs"),
                    Post.id.value > MissionRosterCapacity);
            int32 Bows = 0, Engines = 0, Other = 0, MeleeFoot = 0, Figures = 0;
            for (const auto& Unit : Scenario.units)
                if (Unit.regiment == Post.id)
                {
                    ++Figures;
                    if (Unit.platform == battle::BattlePlatform::Catapult)
                        ++Engines;
                    else if (Unit.platform == battle::BattlePlatform::Ballista)
                        FixedBallistas += Post.wall_detachment && Post.team != AttackingTeam && Post.speed == 0.f &&
                            Unit.speed == 0.f && Unit.pose.position.z == battle::MarchFortressTowerWalkHeight(Fort);
                    else if (Unit.archer && Unit.ranged_weapon == battle::RangedWeapon::Bow)
                    {
                        ++Bows;
                        PersianFootBowmen += Post.team == AttackingTeam && Unit.platform == battle::BattlePlatform::None &&
                            Unit.troop != battle::UnitTroop::Mounted;
                        const auto& At = Unit.pose.position;
                        ArchersOnGate += Post.wall_detachment && Post.team != AttackingTeam &&
                            FMath::IsNearlyEqual(At.z, GateRoof, .005f) &&
                            At.x > Gate.min_x && At.x < Gate.max_x && At.y > Gate.min_y && At.y < Gate.max_y;
                    }
                    else
                    {
                        ++Other;
                        MeleeFoot += Unit.platform == battle::BattlePlatform::None &&
                            Unit.troop != battle::UnitTroop::Mounted && !Unit.archer;
                    }
                }
            if (Post.team != AttackingTeam)
                continue;
            ArcherCompanies += Bows >= 25 && Other <= 3 && Engines == 0;
            MeleeRegiments += MeleeFoot >= 25 && MeleeFoot > Figures / 2 && Engines == 0;
            const auto Footprint = battle::Footprint(Post.formation, uint32(Figures));
            for (const auto& [OtherPose, OtherFootprint] : AttackerDeployments)
                TestFalse(TEXT("Persian formations start in distinct deployment areas"),
                    battle::RectanglesOverlap(Post.pose, Footprint, OtherPose, OtherFootprint));
            AttackerDeployments.emplace_back(Post.pose, Footprint);
            if (!Engines)
                continue;
            CatapultCount += Engines;
            const auto Leaf = std::ranges::find(Command.hierarchy.nodes, Post.id, &battle::command::CommandNode::regiment);
            if (!TestTrue(TEXT("Every battery belongs to a regiment command"), Leaf != Command.hierarchy.nodes.end()))
                continue;
            const auto Group = std::ranges::find(Command.hierarchy.nodes, Leaf->parent, &battle::command::CommandNode::id);
            if (!TestTrue(TEXT("Every battery has its own artillery group"), Group != Command.hierarchy.nodes.end()))
                continue;
            ArtilleryGroups.Add(Group->id.value);
            TestEqual(TEXT("An artillery group carries no infantry command"), int32(Group->children.size()), 1);
            TestTrue(TEXT("An artillery group has its own live command scope"), battle::command::IsCommandRoot(*Group) &&
                bool(Group->commander) && bool(Leaf->commander));
            const auto Task = std::ranges::find(Command.missions, Group->id, &battle::command::CommandTask::recipient);
            if (TestTrue(TEXT("The group has a firing-area task"), Task != Command.missions.end()))
            {
                const auto At = Task->intent.objective_position;
                FiringStations.Add(FVector(At.x, At.y, At.z));
                const float Range = battle::Distance(At, GateCenter);
                TestTrue(TEXT("Its firing area has clearance from the catapult range limits"), Range > 15.f && Range < 38.f);
                TestTrue(TEXT("The artillery group starts on its assigned station"),
                    battle::Distance(At, Post.pose.position) < .1f);
            }
        }
        TestEqual(TEXT("Persia has a dedicated foot bow company"), ArcherCompanies, 1);
        TestEqual(TEXT("Persia deploys 70 foot bowmen"), PersianFootBowmen, 70);
        TestEqual(TEXT("Persia has five melee infantry regiments"), MeleeRegiments, 5);
        TestEqual(TEXT("Persia deploys two separate catapults"), CatapultCount, 2);
        TestEqual(TEXT("The batteries have separate command groups"), ArtilleryGroups.Num(), 2);
        TestEqual(TEXT("The batteries occupy different firing stations"), FiringStations.Num(), 2);
        TestEqual(TEXT("Four Greek bowmen occupy the gatehouse roof"), ArchersOnGate, 4);
        TestEqual(TEXT("Two Greek ballistas stay emplaced on tower roofs"), FixedBallistas, 2);
    };
    const auto Items = RegimentGameModules::PlayablePresets(TEXT("ancient"), FString{});
    const auto* Item = Items.FindByPredicate([](const auto& Entry) { return Entry.Id == MissionAntiqueFortressId; });
    if (!TestNotNull(TEXT("Siege is selectable among Antiquity scenarios"), Item))
        return false;
    TestTrue(TEXT("Siege is a fictional exercise"), Item->bPlayableExercise && !Item->bHistorical);
    FMissionPreset Preset;
    FText Error;
    if (!TestTrue(TEXT("Menu preset loads"), RegimentGameModules::LoadPlayable(TEXT("ancient"), FString{}, *Item, Preset, Error)))
        return false;
    TestTrue(*Error.ToString(), RegimentMissionPresets::Validate(Preset, Error));
    TestEqual(TEXT("Greek defenders"), Preset.Era.BlueFaction, FString(TEXT("greece")));
    TestEqual(TEXT("Persian attackers"), Preset.Era.OrangeFaction, FString(TEXT("persia")));
    TestEqual(TEXT("The objective gives both armies ten minutes"), Preset.Objective.TimeLimitSeconds, 600);
    const auto Opening = MakeMissionOpening(Preset);
    const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
    if (!TestTrue(TEXT("Scenario declares the navigable fortress"), Scenario.fortress.has_value()))
        return false;
    CheckSiegeForces(Scenario, 1);
    const auto& Fortress = *Scenario.fortress;
    int32 ReserveCount = 0, PostCount = 0, TowerBowPosts = 0, Ballistas = 0, Catapults = 0;
    for (const auto& Regiment : Scenario.regiments)
    {
        const auto Offset = Regiment.pose.position - Fortress.center;
        if (Regiment.wall_detachment)
        {
            ++PostCount;
            TSet<FVector> Stations;
            int32 Count = 0;
            for (const auto& Unit : Scenario.units)
                if (Unit.regiment == Regiment.id)
                {
                    const auto& P = Unit.pose.position;
                    Stations.Add(FVector(P.x, P.y, P.z));
                    ++Count;
                    Ballistas += Unit.platform == battle::BattlePlatform::Ballista;
                }
            TestEqual(TEXT("Every garrison member has their own physical station"), Stations.Num(), Count);
            if (FMath::IsNearlyEqual(Offset.z, battle::MarchFortressGateWalkHeight(Fortress), .005f))
                TestEqual(TEXT("The gatehouse roof has a four-person bow post"), Count, 4);
            else if (Offset.z > Fortress.walk_height)
            {
                TowerBowPosts += Count == 4;
                TestEqual(TEXT("High garrisons use the tower roof rather than the gallery"),
                    Offset.z, battle::MarchFortressTowerWalkHeight(Fortress));
                TestTrue(TEXT("A tower has a bow post or one emplaced engine"), Count == 4 || Count == 1);
            }
            else
            {
                TestTrue(TEXT("One 4–6 person detachment per occupied wall section"), Count >= 4 && Count <= 6);
                TestEqual(TEXT("The ordinary garrison uses wall height"), Offset.z, Fortress.walk_height);
            }
            TestTrue(TEXT("Wall garrison belongs to Greeks"), Regiment.team == 0);
        }
        else if (Regiment.team == 0)
        {
            ++ReserveCount;
            TestTrue(TEXT("Greek reserve stations lie in the courtyard"),
                FMath::Abs(Offset.x) < Fortress.half_width && FMath::Abs(Offset.y) < Fortress.half_height);
        }
        else
            TestTrue(TEXT("Persian formations deploy well outside the western wall"), Offset.x < -Fortress.half_width - 25.f);
    }
    for (const auto& Unit : Scenario.units)
        Catapults += Unit.platform == battle::BattlePlatform::Catapult;
    TestEqual(TEXT("All corner towers have four archers"), TowerBowPosts, 4);
    TestEqual(TEXT("Two Greek ballistas defend the western towers"), Ballistas, 2);
    TestEqual(TEXT("Two Persian catapults deploy for the siege"), Catapults, 2);
    TestEqual(TEXT("There are exactly two reserve regiments"), ReserveCount, 2);
    TestTrue(TEXT("Several wall sections have independent posts"), PostCount >= 8);
    auto World = battle::CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("BattleCore can load the opening"), bool(World)))
        return false;
    auto& Battle = World.value;
    const auto OfficerId = Scenario.officers.front().unit;
    if (!TestTrue(TEXT("Greek infantry officer can be possessed"),
        battle::AcquireControl(Battle, OfficerId) == battle::Status::Ok))
        return false;
    auto* Officer = battle::FindUnit(Battle, OfficerId);
    {
        const auto GateId = battle::FortressGateSegment(Battle);
        const auto Engine = std::ranges::find(Battle.units, battle::BattlePlatform::Catapult, &battle::UnitState::platform);
        std::vector<battle::UnitId> RoofBowmen;
        std::optional<battle::UnitId> AboveOpening;
        const float Roof = battle::MarchFortressGateWalkHeight(Fortress);
        for (const auto& Unit : Battle.units)
        {
            if (!Unit.archer || Unit.pose.position.z != Roof || battle::UnitTeam(Battle, Unit) != 0)
                continue;
            RoofBowmen.push_back(Unit.id);
            if (battle::SiegeSegmentAt(Battle, Unit.pose.position) == GateId)
                AboveOpening = Unit.id;
        }
        TestEqual(TEXT("The authored gate roof has four live bow positions"), int32(RoofBowmen.size()), 4);
        if (!TestTrue(TEXT("The gate controls a passage below the archers"),
            GateId && AboveOpening.has_value() && Engine != Battle.units.end()))
            return false;
        TestTrue(TEXT("The passage can be opened by the Persian siege battery"),
            battle::DamageSiegeSegment(Battle, GateId, Engine->id, battle::SiegeGateHits));
        TestTrue(TEXT("Opening the gate keeps the masonry and its bowmen"),
            !battle::SiegeSegmentIntact(Battle, GateId) && std::ranges::all_of(RoofBowmen, [&](battle::UnitId Id)
            {
                const auto* Figure = battle::FindUnit(Battle, Id);
                return Figure && Figure->alive && Figure->pose.position.z == Roof;
            }));

        auto* Vacated = battle::FindUnit(Battle, *AboveOpening);
        const auto RoofPostId = Vacated->regiment;
        const auto Station = Vacated->pose;
        Vacated->alive = false;
        Vacated->health = 0.f;
        Vacated->control = battle::ControlMode::Dead;
        std::erase(battle::FindRegiment(Battle, RoofPostId)->units, Vacated->id);
        battle::Command Refill;
        Refill.kind = battle::CommandKind::ReinforceWall;
        Refill.unit = OfficerId;
        Refill.regiment = Officer->regiment;
        const battle::CommandEnvelope Enqueue{Battle.tick, 1, Refill};
        const auto Navigation = MakeMissionNavigation(Battle.scenario.obstacles, Preset.Field);
        TestTrue(TEXT("The courtyard reserve can receive a post reinforcement order"),
            bool(battle::Step(Battle, std::span(&Enqueue, 1), {}, Navigation)));
        const auto* RoofPost = battle::FindRegiment(Battle, RoofPostId);
        TestTrue(TEXT("A Greek reserve bowman can still refill the roof over an open gate"), RoofPost &&
            std::ranges::any_of(RoofPost->units, [&](battle::UnitId Id)
            {
                const auto* Figure = battle::FindUnit(Battle, Id);
                return Figure && Figure->alive && Figure->pose == Station;
            }));
        Officer = battle::FindUnit(Battle, OfficerId);
    }
    Officer->pose.position = Fortress.ladder_feet.front();
    const auto Post = std::ranges::find_if(Battle.regiments, [](const auto& Regiment) { return Regiment.wall_detachment; });
    if (Post != Battle.regiments.end())
        TestFalse(TEXT("Garrison stays out of normal regiment selection"),
            RegimentOfficerOrders::CanSelectRegiment(Battle, OfficerId, Post->id));
    TestTrue(TEXT("A nearby officer can address station orders to the western posts"),
        !RegimentOfficerOrders::WallPosts(Battle, OfficerId).empty());
    const auto Climb = battle::FortressLadderDestination(Battle, OfficerId, true);
    if (!TestTrue(TEXT("Officer can use an interior ladder on foot"), Climb.has_value()))
        return false;
    battle::Command Traverse;
    Traverse.kind = battle::CommandKind::UseFortressLadder;
    Traverse.unit = OfficerId;
    Traverse.pose.position = *Climb;
    TestTrue(TEXT("Climb is executed through BattleCore"), battle::ApplyControlCommand(Battle, Traverse) == battle::Status::Ok);
    Officer->desired_velocity = {-Officer->speed, 0.f, 0.f};
    for (int32 Step = 0; Step < 100; ++Step)
        battle::AdvanceControlled(Battle, .05f);
    TestEqual(TEXT("Walking never drops the officer through the wall"), Officer->pose.position.z, Fortress.walk_height);
    TestTrue(TEXT("The outer parapet prevents walking off"), Officer->pose.position.x >=
        Fortress.center.x - Fortress.half_width - Fortress.wall_half_thickness);
    const auto Descent = battle::FortressLadderDestination(Battle, OfficerId, false);
    if (!TestTrue(TEXT("Officer can descend from the wall"), Descent.has_value()))
        return false;
    Traverse.pose.position = *Descent;
    TestTrue(TEXT("Descent restores ground level"), battle::ApplyControlCommand(Battle, Traverse) == battle::Status::Ok &&
        Officer->pose.position == Fortress.ladder_feet.front());
    const auto Persian = std::ranges::find_if(Battle.officers, [&](const auto& Record)
    {
        const auto* Figure = battle::FindUnit(Battle, Record.unit);
        return Figure && Figure->troop != battle::UnitTroop::Mounted && battle::UnitTeam(Battle, *Figure) == 1;
    });
    if (!TestTrue(TEXT("Scenario deploys a Persian foot officer"), Persian != Battle.officers.end()))
        return false;
    TestTrue(TEXT("Test can take core control of the attacker"),
        battle::AcquireControl(Battle, Persian->unit) == battle::Status::Ok);
    battle::FindUnit(Battle, Persian->unit)->pose.position = Fortress.ladder_feet.front();
    TestFalse(TEXT("Persian officers cannot use a defender's ladder"),
        battle::FortressLadderDestination(Battle, Persian->unit, true).has_value());

    const auto* AttackItem = Items.FindByPredicate([](const auto& Entry) { return Entry.Id == MissionAntiqueFortressAttackId; });
    FMissionPreset Attack;
    if (!TestNotNull(TEXT("The Persian playable attack is selectable"), AttackItem) ||
        !TestTrue(TEXT("The Persian attack preset loads"),
            RegimentGameModules::LoadPlayable(TEXT("ancient"), FString{}, *AttackItem, Attack, Error)))
        return false;
    TestTrue(*Error.ToString(), RegimentMissionPresets::Validate(Attack, Error));
    TestEqual(TEXT("The attacker is playable as Persia"), Attack.Era.BlueFaction, FString(TEXT("persia")));
    TestEqual(TEXT("Greek defenders remain in the fortress"), Attack.Era.OrangeFaction, FString(TEXT("greece")));
    const auto AttackOpening = MakeMissionOpening(Attack);
    const auto AttackScenario = BuildPresetBattle(Attack, AttackOpening, EMissionDeployment::AuthoredStart);
    if (!TestTrue(TEXT("The attack uses the same siege terrain"), AttackScenario.fortress.has_value()))
        return false;
    CheckSiegeForces(AttackScenario, 0);
    TestEqual(TEXT("Greek side owns the fortress in the attack variant"), AttackScenario.fortress->defending_team, 1);
    TestTrue(TEXT("The Persian approach faces the fortress"), std::ranges::all_of(AttackOpening, [](const auto& Regiment)
    {
        return Regiment.team == 0 ? battle::Forward(Regiment.pose.yaw).x > 0.f
            : battle::Forward(Regiment.pose.yaw).x < 0.f;
    }));
    TestTrue(TEXT("Persian attack opening loads into BattleCore"), bool(battle::CreateWorld(AttackScenario, 42)));
    return true;
}
#endif
