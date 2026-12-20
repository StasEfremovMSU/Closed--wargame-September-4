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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAncientSiegeCatalogTest, "RegimentBattle.Eras.AncientSiegeCatalog",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAncientSiegeCatalogTest::RunTest(const FString& Parameters)
{
    const auto BuiltIns = RegimentMissionPresets::BuiltIns();
    const auto Playable = RegimentGameModules::PlayablePresets(TEXT("ancient"), FString{});
    const FGuid RetiredIds[] = {
        FGuid(0x10371F92, 0x7EAC4324, 0x9DEB6974, 0x0044B631),
        FGuid(0x65FD15EB, 0x15464DAF, 0xB29F8DDE, 0x90395C87),
        FGuid(0x6C326E44, 0xB6484ABB, 0x893D83EE, 0xDB4F9D6F),
    };
    for (const FGuid Id : RetiredIds)
    {
        const auto Matches = [Id](const FMissionPresetListItem& Item) { return Item.Id == Id; };
        TestFalse(TEXT("The retired scenario is absent from the editor's built-in catalog"), BuiltIns.ContainsByPredicate(Matches));
        TestFalse(TEXT("The retired scenario is absent from the Antiquity menu"), Playable.ContainsByPredicate(Matches));
        FMissionPreset Preset;
        TestFalse(TEXT("The retired scenario cannot be loaded by built-in ID"), RegimentMissionPresets::LoadBuiltIn(Id, Preset));
        FText Error;
        const FMissionPresetListItem StaleMenuItem{Id, FString{}, true, TEXT("ancient"), false, false, true};
        TestFalse(TEXT("A stale menu item cannot open a retired scenario"),
            RegimentGameModules::LoadPlayable(TEXT("ancient"), FString{}, StaleMenuItem, Preset, Error));
    }

    const auto* Paphos = Playable.FindByPredicate([](const FMissionPresetListItem& Item)
    {
        return Item.Id == MissionPalaepaphosId;
    });
    if (!TestNotNull(TEXT("Palaepaphos remains in the Antiquity menu"), Paphos))
        return false;
    FMissionPreset Preset;
    FText Error;
    TestTrue(TEXT("Palaepaphos opens as a historical mission"), Paphos->bHistorical &&
        RegimentGameModules::LoadPlayable(TEXT("ancient"), FString{}, *Paphos, Preset, Error));
    TestEqual(TEXT("Palaepaphos opens on its historical terrain"), Preset.Terrain, battle::MarchTerrain::Palaepaphos);
    TestEqual(TEXT("The siege lasts up to twenty minutes"), Preset.Objective.TimeLimitSeconds, 1200);
    return !HasAnyErrors();
}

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
            const bool bChariot = Platforms[Index] == BattlePlatform::ScythedChariot;
            if (bChariot)
            {
                const auto Regiment = std::ranges::find(Scenario.regiments, RegimentId, &battle::RegimentSpec::id);
                TestTrue(TEXT("Chariot teams leave clearance between ranks"),
                    Regiment != Scenario.regiments.end() && Regiment->formation.spacing_m >= 6.4f);
                const auto& Hierarchy = Scenario.command_setup->hierarchy;
                const auto Leaf = std::ranges::find(Hierarchy.nodes, RegimentId, &battle::command::CommandNode::regiment);
                TestTrue(TEXT("The chariot formation belongs to its group without a separate commander"),
                    Leaf != Hierarchy.nodes.end() && Leaf->parent && !Leaf->commander);
                TestFalse(TEXT("The chariot formation has no support assignments"),
                    std::ranges::any_of(Hierarchy.support, [&](const auto& Assignment)
                    { return Assignment.command.value == RegimentId.value; }));
            }
            const bool bArtillery = battle::IsSiegeEngine(Platforms[Index]);
            const int32 ExpectedStaff = bChariot ? 0 : bArtillery ? 2 : MissionCommandStaffCount;
            TestEqual(TEXT("Each platform has its own command staff complement"), StaffCount, ExpectedStaff);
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

    // Keep the platforms' original firing lanes in this test fixture.
    Preset.FigureTarget = 0;
    Preset.Field = {};
    for (auto& Entry : Preset.Roster)
        Entry.bEnabled = false;
    const auto Place = [](FMissionPreset& Target, int32 Slot, FMissionRosterEntry Entry, float X, float Y)
    {
        Entry.Group = 2;
        Entry.StartX = X;
        Entry.StartY = Y;
        Target.Roster[Slot] = Entry;
    };
    const auto PlacePlatform = [&](int32 Slot, battle::BattlePlatform Type, int32 Count, float X, float Y, int32 Group)
    {
        FMissionRosterEntry Entry;
        Entry.Platform = Type;
        Entry.PlatformCount = Count;
        Place(Preset, Slot, Entry.Clamped(), X, Y);
        Preset.Roster[Slot].Group = Group;
    };
    using enum battle::BattlePlatform;
    Place(Preset, 0, {18, 5, 10}, -11.f, 0.f);
    PlacePlatform(1, IndianElephant, 2, -18.f, -9.f, 2);
    PlacePlatform(2, ScythedChariot, 3, -15.f, 11.f, 3);
    PlacePlatform(3, Catapult, 2, -20.f, -23.f, 1);
    PlacePlatform(4, Ballista, 2, -12.f, 23.f, 3);
    const int32 Orange = MissionRegimentsPerTeam;
    Place(Preset, Orange, {22, 6, 10}, 12.f, 0.f);
    PlacePlatform(Orange + 1, AfricanElephant, 2, 12.f, -21.f, 1);
    Place(Preset, Orange + 2, {16, 0, 8}, 9.f, 23.f);
    Preset.Roster[Orange + 2].Group = 3;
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPalaepaphosGarrisonTest, "RegimentBattle.Eras.PalaepaphosGarrison",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPalaepaphosGarrisonTest::RunTest(const FString& Parameters)
{
    using namespace battle;
    FMissionPreset Preset;
    if (!TestTrue(TEXT("Palaepaphos loads"), RegimentMissionPresets::LoadBuiltIn(MissionPalaepaphosId, Preset)))
        return false;
    const auto Opening = MakeMissionOpening(Preset);
    const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
    auto Created = CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("Palaepaphos creates a tactical fortress"), bool(Created) && Scenario.fortress.has_value()))
        return false;
    auto& World = Created.value;
    const auto& Fort = *Scenario.fortress;
    const auto Defender = RegimentOfficerOrders::FindOfficer(World, 0);
    if (!TestTrue(TEXT("The player can take control of a Cypriot officer"), AcquireControl(World, Defender) == Status::Ok))
        return false;
    auto* Officer = FindUnit(World, Defender);
    int32 WallPosts = 0;
    for (const auto& Post : Scenario.regiments)
    {
        if (!Post.wall_detachment)
            continue;
        ++WallPosts;
        TestTrue(TEXT("Garrison post IDs are beyond player-editable roster IDs"), Post.id.value > MissionRosterCapacity);
        TestEqual(TEXT("The fortress posts belong to the defenders"), Post.team, Fort.defending_team);
        TestFalse(TEXT("Garrison stays out of normal regiment selection"),
            RegimentOfficerOrders::CanSelectRegiment(World, Defender, Post.id));
        TSet<FVector> Stations;
        int32 Figures = 0;
        for (const auto& Unit : Scenario.units)
        {
            if (Unit.regiment != Post.id)
                continue;
            const auto P = Unit.pose.position;
            Stations.Add(FVector(P.x, P.y, P.z));
            ++Figures;
        }
        TestEqual(TEXT("Every garrison member has their own physical station"), Stations.Num(), Figures);
    }
    TestTrue(TEXT("The fortress walls have separate garrison posts"), WallPosts > 1);

    const auto Attacker = std::ranges::find_if(World.officers, [&](const auto& Record)
    {
        const auto* Figure = FindUnit(World, Record.unit);
        return Figure && Figure->troop != UnitTroop::Mounted && Figure->platform == BattlePlatform::None &&
            UnitTeam(World, *Figure) != Fort.defending_team;
    });
    const auto GateId = FortressGateSegment(World);
    const auto OuterGateId = FortressOuterGateSegment(World);
    if (!TestTrue(TEXT("A Persian officer faces both closed gates"),
        Attacker != World.officers.end() && GateId && OuterGateId &&
        SiegeSegmentIntact(World, GateId) && SiegeSegmentIntact(World, OuterGateId)))
        return false;
    const UnitId AttackerId = Attacker->unit;

    std::vector<UnitId> RoofBowmen;
    UnitId FlankingBowman;
    const auto Court = MarchPalaepaphosCourt(Fort);
    if (!TestTrue(TEXT("The four towers enclose an open court"), Court.has_value()))
        return false;
    const float Roof = MarchFortressGateWalkHeight(Fort);
    for (const auto& Figure : World.units)
    {
        if (Figure.alive && Figure.archer && Figure.pose.position.z == Roof && UnitTeam(World, Figure) == Fort.defending_team)
        {
            RoofBowmen.push_back(Figure.id);
            const auto Low = Court->Point(-1.25f, -7.5f), High = Court->Point(3.75f, -2.5f);
            const auto& P = Figure.pose.position;
            TestTrue(TEXT("The post stands on masonry beside the entrance"),
                P.x > Low.x && P.x < High.x && P.y > Low.y && P.y < High.y && SiegeSegmentAt(World, P) != GateId);
            FlankingBowman = Figure.id;
        }
    }
    TestEqual(TEXT("The gate roof has four defenders with bows"), int32(RoofBowmen.size()), 4);
    TestTrue(TEXT("The outer door opens independently, leaving the inner door closed"),
        DamageSiegeSegment(World, OuterGateId, AttackerId, SiegeGateHits) &&
        !SiegeSegmentIntact(World, OuterGateId) && SiegeSegmentIntact(World, GateId));
    TestTrue(TEXT("The second door opens when it takes enough siege damage"),
        DamageSiegeSegment(World, GateId, AttackerId, SiegeGateHits) && !SiegeSegmentIntact(World, GateId));
    TestTrue(TEXT("Breaching the doors leaves the masonry and its bowmen on the roof"),
        std::ranges::all_of(RoofBowmen, [&](UnitId Id)
        {
            const auto* Figure = FindUnit(World, Id);
            return Figure && Figure->alive && Figure->pose.position.z == Roof;
        }));

    auto* Vacated = FindUnit(World, FlankingBowman);
    if (!TestNotNull(TEXT("A garrison station is available on the flanking tower"), Vacated))
        return false;
    const auto RoofPostId = Vacated->regiment;
    const auto Station = Vacated->pose;
    Vacated->alive = false;
    Vacated->health = 0.f;
    Vacated->control = ControlMode::Dead;
    std::erase(FindRegiment(World, RoofPostId)->units, Vacated->id);

    Command Refill;
    Refill.kind = CommandKind::ReinforceWall;
    Refill.unit = Defender;
    Refill.regiment = Officer->regiment;
    const CommandEnvelope Input{World.tick, 1, Refill};
    const auto Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
    if (!TestTrue(TEXT("The battle processes the officer's reinforcement order"),
        bool(Step(World, std::span{&Input, 1}, {}, Navigation))))
        return false;
    TestTrue(TEXT("The officer's reserve supplies a replacement"),
        std::ranges::any_of(World.events, [&](const auto& Event)
        {
            return Event.kind == EventKind::OrderChanged && Event.source == Defender &&
                Event.regiment == Refill.regiment && Event.amount == 1.f;
        }));
    const auto* RoofPost = FindRegiment(World, RoofPostId);
    TestTrue(TEXT("A reserve bowman now occupies the vacant station on the flanking tower"),
        RoofPost && std::ranges::any_of(RoofPost->units, [&](UnitId Id)
        {
            const auto* Figure = FindUnit(World, Id);
            return Figure && Figure->alive && Figure->archer && Figure->pose == Station;
        }));

    Officer = FindUnit(World, Defender);
    Officer->pose.position = Fort.ladder_feet.front();
    TestTrue(TEXT("A nearby officer can give orders to the western posts"),
        !RegimentOfficerOrders::WallPosts(World, Defender).empty());
    const auto Climb = FortressLadderDestination(World, Defender, true);
    if (!TestTrue(TEXT("The defending officer can use an interior ladder"), Climb.has_value()))
        return false;
    Command Traverse;
    Traverse.kind = CommandKind::UseFortressLadder;
    Traverse.unit = Defender;
    Traverse.pose.position = *Climb;
    TestTrue(TEXT("The officer climbs onto the wall"), ApplyControlCommand(World, Traverse) == Status::Ok);
    Officer->desired_velocity = {-Officer->speed, 0.f, 0.f};
    for (int32 Index = 0; Index < 100; ++Index)
        AdvanceControlled(World, .05f);
    TestEqual(TEXT("Walking never drops the officer through the wall"), Officer->pose.position.z, Fort.walk_height);
    TestTrue(TEXT("The outer parapet prevents walking off"), Officer->pose.position.x >=
        Fort.center.x - Fort.half_width - Fort.wall_half_thickness);
    const auto Descent = FortressLadderDestination(World, Defender, false);
    if (!TestTrue(TEXT("The defending officer can descend from the wall"), Descent.has_value()))
        return false;
    Traverse.pose.position = *Descent;
    TestTrue(TEXT("Descent restores ground level"), ApplyControlCommand(World, Traverse) == Status::Ok &&
        Officer->pose.position == Fort.ladder_feet.front());
    TestTrue(TEXT("The simulation can take control of the attacker"), AcquireControl(World, AttackerId) == Status::Ok);
    FindUnit(World, AttackerId)->pose.position = Fort.ladder_feet.front();
    TestFalse(TEXT("Persian officers cannot use a defender's ladder"),
        FortressLadderDestination(World, AttackerId, true).has_value());
    return !HasAnyErrors();
}
#endif
