#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentMissionScenario.h"
#include "RegimentAncientFigures.h"
#include "RegimentGameModules.h"
#include "RegimentMarchBoard.h"
#include "RegimentRingMapScenery.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/Magic.h"
#include "battle/Simulation.h"
#include "battle/Terrain.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMeetingEngagementTest, "RegimentBattle.Mission.MeetingEngagement",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMeetingEngagementTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    Preset.Terrain = battle::MarchTerrain::OpenField;
    Preset.Field = {360, 200};
    Preset.bDirectDeployment = true;
    Preset.bAdaptiveBattle = true;
    for (int32 Index = 0; Index < MissionRegimentCount; ++Index)
    {
        auto& Entry = Preset.Roster[Index];
        const int32 Slot = Index % MissionRegimentsPerTeam;
        const bool bBlue = Index < MissionRegimentsPerTeam;
        Entry.bEnabled = Slot < 2;
        Entry.Group = 2;
        Entry.StartX = bBlue ? -62.f : 62.f;
        Entry.StartY = Slot == 0 ? 0.f : 24.f;
    }

    const auto Opening = MakeMissionOpening(Preset.Roster, Preset.Terrain, Preset.Field, Preset.FigureTarget);
    const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
    auto Created = battle::CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("The meeting engagement loads through the mission builder"), bool(Created)))
        return false;
    auto& World = Created.value;
    const auto Navigation = MakeMissionNavigation(Scenario.obstacles, Preset.Field);
    const auto Separation = [&World]
    {
        const auto* Blue = battle::FindRegiment(World, {1});
        const auto* Orange = battle::FindRegiment(World, {MissionRegimentsPerTeam + 1});
        return Orange->pose.position.x - Blue->pose.position.x;
    };
    const float Start = Separation();
    TestTrue(TEXT("The armies start beyond the generals' normal 90 m observation radius"), Start > 120.f);
    float Closest = Start;
    for (int32 Tick = 0; Tick < 600 && Closest > Start - 25.f; ++Tick)
    {
        if (!battle::Step(World, {}, {}, Navigation))
        {
            AddError(TEXT("The meeting engagement failed to step."));
            return false;
        }
        Closest = FMath::Min(Closest, Separation());
    }
    AddInfo(FString::Printf(TEXT("Meeting engagement separation: %.1f m to %.1f m by tick %llu"), Start, Closest, World.tick));
    TestTrue(TEXT("The front closes by at least 25 m in the first 30 s"), Closest <= Start - 25.f);

    auto BlockedScenario = Scenario;
    const float MapEdge = Preset.Field.HalfHeight();
    BlockedScenario.obstacles.push_back({-1.f, -MapEdge, 1.f, MapEdge, true, battle::TerrainFeature::StoneWall});
    auto Blocked = battle::CreateWorld(BlockedScenario, 42);
    if (!TestTrue(TEXT("The same battle loads with its central passage blocked"), bool(Blocked)))
        return false;
    const auto BlockedNavigation = MakeMissionNavigation(BlockedScenario.obstacles, Preset.Field);
    for (int32 Tick = 0; Tick < 360; ++Tick)
    {
        if (!battle::Step(Blocked.value, {}, {}, BlockedNavigation))
        {
            AddError(TEXT("The blocked meeting engagement failed to step."));
            return false;
        }
    }
    const auto* Blue = battle::FindRegiment(Blocked.value, {1});
    const auto* Orange = battle::FindRegiment(Blocked.value, {MissionRegimentsPerTeam + 1});
    AddInfo(FString::Printf(TEXT("Blocked meeting engagement front X: %.1f m, %.1f m"), Blue->pose.position.x, Orange->pose.position.x));
    TestTrue(TEXT("Holding at a blocked passage does not drag the advancing regiments backwards"),
        Blue->pose.position.x >= -63.f && Orange->pose.position.x <= 63.f);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSinenaBridgeTest, "RegimentBattle.Mission.SinenaBridge",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

namespace
{
void CheckSinenaBoard(FAutomationTestBase& Test, const FMissionPreset& Preset, const TArray<FVector>& Occupants,
    bool bPaired = true)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    AActor* Owner = World->SpawnActor<AActor>();
    {
        FRegimentMarchBoard Board(*Owner, FVector::ZeroVector, false);
        if (!bPaired)
            Board.SetTerrain(Preset.Terrain, Preset.Field, MissionSinenaBridgeId);
        Board.SetTerrain(Preset.Terrain, Preset.Field, Preset.Id);
        const TInlineComponentArray<UInstancedStaticMeshComponent*> Instances(Owner);
        TArray<FBox> Stonework;
        TArray<FBox> Roofs;
        for (const auto* Component : Instances)
        {
            const UStaticMesh* Mesh = Component->GetStaticMesh();
            if (!Mesh)
                continue;
            const FName Shape = Mesh->GetFName();
            if (Shape != TEXT("Cube") && Shape != TEXT("Cylinder") && Shape != TEXT("Cone"))
                continue;
            for (int32 Index = 0; Index < Component->GetInstanceCount(); ++Index)
            {
                FTransform Transform;
                if (Component->GetInstanceTransform(Index, Transform, true))
                    (Shape == TEXT("Cone") ? Roofs : Stonework).Add(Mesh->GetBoundingBox().TransformBy(Transform));
            }
        }

        const TInlineComponentArray<UDynamicMeshComponent*> Surfaces(Owner);
        const auto GalleryAt = [&](double X, double Y, double Z)
        {
            const FVector Start(X - 500., Y, Z), End(X + 500., Y, Z);
            for (const auto* Surface : Surfaces)
            {
                if (!Surface->Bounds.GetBox().Intersect(FBox(Start, End)))
                    continue;
                const FTransform ToWorld = Surface->GetComponentTransform();
                const auto* Mesh = Surface->GetMesh();
                for (const int32 Index : Mesh->TriangleIndicesItr())
                {
                    FVector A, B, C, Hit, Normal;
                    Mesh->GetTriVertices(Index, A, B, C);
                    if (FMath::SegmentTriangleIntersection(Start, End, ToWorld.TransformPosition(A),
                        ToWorld.TransformPosition(B), ToWorld.TransformPosition(C), Hit, Normal))
                        return true;
                }
            }
            return false;
        };
        if (!bPaired)
        {
            for (const double X : {-2400., 2400.})
                Test.TestFalse(TEXT("Custom Sinena boards keep the middle of the bridge open to the sky"),
                    GalleryAt(X, 200., 1025.));
            const auto TowerCount = [&](FName Name)
            {
                int32 Count = 0;
                for (const auto* Component : Instances)
                    if (const UStaticMesh* Mesh = Component->GetStaticMesh(); Mesh && Mesh->GetFName() == Name)
                        Count += Component->GetInstanceCount();
                return Count;
            };
            Test.TestEqual(TEXT("Custom Sinena keeps its two old fighting towers"), TowerCount(TEXT("FortTowerCorner")), 2);
            Test.TestEqual(TEXT("Custom Sinena keeps its two old northern towers"), TowerCount(TEXT("TowerRoundHigh")), 2);
        }
        for (const double X : {-2400., 2400.})
        {
            if (!bPaired)
                break;
            Test.TestTrue(TEXT("Each gate carries masonry above its central opening"), GalleryAt(X, 200., 1025.));
            for (const double Y : {-1400., 200., 1400.})
                Test.TestFalse(TEXT("The roadway remains open under each gate gallery"), GalleryAt(X, Y, 320.));
            for (const double Y : {-1900., 1900.})
            {
                const auto AtTower = [X, Y](const FBox& Bounds)
                {
                    const FVector Center = Bounds.GetCenter();
                    return FMath::Abs(Center.X - X) < 70. && FMath::Abs(Center.Y - Y) < 70. &&
                        (Y < 0. ? Bounds.Max.Y <= -1500. : Bounds.Min.Y >= 1500.);
                };
                Test.TestTrue(TEXT("Each round gate tower is carried by a pier below the waterline"),
                    Stonework.ContainsByPredicate([&](const FBox& Bounds)
                    { return AtTower(Bounds) && Bounds.Min.Z < -224. && Bounds.Max.Z >= 0. && Bounds.GetSize().Y > 500.; }));
                Test.TestTrue(TEXT("Each gate pair has two conical roofs clear of the lane"),
                    Roofs.ContainsByPredicate([&](const FBox& Bounds)
                    { return AtTower(Bounds) && Bounds.Min.Z >= 1200. && Bounds.GetSize().Z > 350.; }));
            }
        }
        for (const FVector& Position : Occupants)
        {
            Test.TestTrue(TEXT("Every elevated defender stands on visible platform masonry"),
                Stonework.ContainsByPredicate([&](const FBox& Bounds)
                {
                    return FMath::IsNearlyEqual(Bounds.Max.Z, Position.Z, 3.) &&
                        Bounds.GetSize().X > 400. && Bounds.GetSize().Y > 400. &&
                        Bounds.IsInsideXY(Position);
                }));
        }
        if (bPaired)
            for (const FVector2D Site : {FVector2D(-6200., -1400.), FVector2D(-6200., 1400.),
                FVector2D(6200., -1400.), FVector2D(6200., 1400.)})
                Test.TestTrue(TEXT("Every old corner carries a raised stone plinth"),
                    Stonework.ContainsByPredicate([Site](const FBox& Bounds)
                    {
                        const FVector Center = Bounds.GetCenter();
                        return FMath::Abs(Center.X - Site.X) < 70. && FMath::Abs(Center.Y - Site.Y) < 70. &&
                            Bounds.Max.Z > 200. && Bounds.GetSize().Y > 180. && Bounds.GetSize().Y < 600.;
                    }));
    }
    World->DestroyWorld(false);
}
}

bool FRegimentSinenaBridgeTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!TestTrue(TEXT("The Sinena chronicle loads through the built-in catalog"),
        RegimentMissionPresets::LoadBuiltIn(MissionSinenaBridgeId, Preset)))
        return false;
    TestTrue(TEXT("The mission briefing describes the open paired gates and their garrison"),
        Preset.Briefing.Contains(TEXT("двое открытых ворот")) &&
        Preset.Briefing.Contains(TEXT("иллюзионист")) && Preset.Briefing.Contains(TEXT("южную пару башен")));
    const auto Opening = MakeMissionOpening(Preset);
    const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
    auto Created = battle::CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("The mission starts with valid deployment and command"), bool(Created)))
        return false;

    int32 AuthoredCombatants[2] = {};
    for (int32 Index = 0; Index < MissionRosterCapacity; ++Index)
        if (const auto& Entry = Preset.Roster[Index]; Entry.bEnabled)
            AuthoredCombatants[MissionTeam(Index)] += Entry.Total() - Entry.CommandStaffCount();
    TestEqual(TEXT("The kingdom has twice the original bridge infantry and artillery"), AuthoredCombatants[0], 168);
    TestEqual(TEXT("The Legion has twice the original bridge infantry"), AuthoredCombatants[1], 446);

    int32 GuardPosts = 0;
    TSet<int32> OccupiedSides;
    TArray<FVector> Occupants;
    for (const auto& Post : Scenario.regiments)
    {
        if (!Post.wall_detachment)
            continue;
        ++GuardPosts;
        TestTrue(TEXT("The two elevated crossbow posts begin at the first gate"),
            Post.team == 0 && FMath::Abs(Post.pose.position.x - 24.f) <= 2.f &&
            FMath::Abs(FMath::Abs(Post.pose.position.y) - 19.f) <= .5f && Post.pose.position.z == 11.f);
        OccupiedSides.Add(Post.pose.position.y < 0.f ? -1 : 1);
        int32 Crossbowmen = 0;
        for (const auto& Unit : Scenario.units)
        {
            if (Unit.regiment != Post.id || Unit.ranged_weapon != battle::RangedWeapon::Crossbow)
                continue;
            ++Crossbowmen;
            const auto P = Unit.pose.position;
            TestTrue(TEXT("The crossbow ranks fit inside their own tower deck"),
                FMath::Abs(P.x - 24.f) < 2.8f && FMath::Abs(P.y - Post.pose.position.y) < 2.8f && P.z == 11.f);
            Occupants.Emplace(P.x * 100., P.y * 100., P.z * 100.);
        }
        TestEqual(TEXT("Each post fields twice the original crossbowmen"), Crossbowmen, 20);
    }
    TestEqual(TEXT("The second gate starts vacant"), GuardPosts, 2);
    TestEqual(TEXT("The two guard posts occupy opposite sides of the roadway"), OccupiedSides.Num(), 2);
    TestTrue(TEXT("The galleries leave the crossing free of fortress gate mechanics"),
        !Scenario.fortress && Scenario.siege_segments.empty());
    const auto Illusionist = std::ranges::find(Scenario.officers, battle::MagicSchool::Illusion,
        &battle::OfficerSpec::magic_school);
    if (TestTrue(TEXT("The illusionist takes part in the defense"), Illusionist != Scenario.officers.end()))
    {
        const auto* Mage = battle::FindUnit(Created.value, Illusionist->unit);
        TestTrue(TEXT("The illusionist starts on a first-gate deck with the tower guard"),
            Mage && FMath::Abs(Mage->pose.position.x - 24.f) < 2.8f &&
            FMath::Abs(FMath::Abs(Mage->pose.position.y) - 19.f) < 2.8f && Mage->pose.position.z == 11.f);
        if (Mage)
        {
            const auto P = Mage->pose.position;
            Occupants.Emplace(P.x * 100., P.y * 100., P.z * 100.);
        }
    }
    CheckSinenaBoard(*this, Preset, Occupants);
    TestEqual(TEXT("Six working catapults cover the interval between barricades"),
        int32(std::ranges::count_if(Scenario.units, [](const auto& Unit)
        { return Unit.platform == battle::BattlePlatform::Catapult && Unit.pose.position.x < 18.f; })), 6);
    TestTrue(TEXT("The attackers' objective is beyond the north abutment"),
        Scenario.objective && Scenario.objective->center.x < -60.f && Scenario.objective->defending_team == 0);

    const auto Navigation = MakeMissionNavigation(Scenario.obstacles, Preset.Field);
    const auto* Vanguard = battle::FindRegiment(Created.value, {MissionRegimentsPerTeam + 1});
    if (!TestTrue(TEXT("The Legion vanguard begins well south of the first barricade"), Vanguard && Vanguard->pose.position.x >= 105.f))
        return false;
    const auto VanguardId = Vanguard->id;
    const float StartX = Vanguard->pose.position.x;
    float ClosestX = StartX;
    bool bReachedDeck = false;
    bool bMeleeOnDeck = false;
    bool bOpeningCrossbowFire = false;
    const auto OnBridgeDeck = [](const battle::UnitState& Unit)
    {
        return Unit.pose.position.z == 0.f && FMath::Abs(Unit.pose.position.x) < battle::SinenaBridgeHalfLength &&
            FMath::Abs(Unit.pose.position.y) < battle::SinenaBridgeHalfWidth;
    };
    for (int32 Tick = 0; Tick < 900 && !(bReachedDeck && bMeleeOnDeck && bOpeningCrossbowFire); ++Tick)
    {
        if (!battle::Step(Created.value, {}, {}, Navigation))
        {
            AddError(TEXT("Sinena's opening battle failed to step."));
            return false;
        }
        for (const auto& Event : Created.value.events)
        {
            if (Event.kind != battle::EventKind::AttackLaunched)
                continue;
            const auto* Source = battle::FindUnit(Created.value, Event.source);
            const auto* Target = battle::FindUnit(Created.value, Event.target);
            if (!Source || !Target)
                continue;
            if (Event.projectile && Source->pose.position.z > 10.f &&
                Source->ranged_weapon == battle::RangedWeapon::Crossbow && Target->pose.position.x > 58.f)
                bOpeningCrossbowFire = true;
            if (!Event.projectile && OnBridgeDeck(*Source) && battle::UnitTeam(Created.value, *Source) == 1 &&
                battle::UnitTeam(Created.value, *Target) == 0)
                bMeleeOnDeck = true;
        }
        if (const auto* Lead = battle::FindRegiment(Created.value, VanguardId); Lead && !Lead->units.empty())
            ClosestX = FMath::Min(ClosestX, Lead->pose.position.x);
        if (!bReachedDeck)
            bReachedDeck = std::ranges::any_of(Created.value.units, [&](const auto& Unit)
            {
                return Unit.alive && OnBridgeDeck(Unit) && battle::UnitTeam(Created.value, Unit) == 1;
            });
    }
    AddInfo(FString::Printf(TEXT("Sinena vanguard X: start %.2f m, closest %.2f m after %llu ticks."),
        StartX, ClosestX, Created.value.tick));
    TestTrue(TEXT("The elevated crossbows cover the approach to the first barricade"), bOpeningCrossbowFire);
    TestTrue(TEXT("A Legion regiment reaches the bridge deck under AI command"), bReachedDeck);
    TestTrue(TEXT("The Legion launches a melee attack from the bridge deck"), bMeleeOnDeck);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentCustomSinenaTest, "RegimentBattle.Mission.SinenaBridgeCustom",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentCustomSinenaTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!TestTrue(TEXT("Load a Sinena terrain preset to use as a custom template"),
        RegimentMissionPresets::LoadBuiltIn(MissionSinenaBridgeId, Preset)))
        return false;
    Preset.Id = FGuid(0x48261C6D, 0xE98D427B, 0xA3C74503, 0xF9B08AA1);
    const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
    int32 GuardPosts = 0;
    for (const auto& Post : Scenario.regiments)
    {
        if (!Post.wall_detachment)
            continue;
        ++GuardPosts;
        TestTrue(TEXT("Custom bridge crossbows keep their posts on the southern shore"),
            Post.pose.position.x > 62.f && FMath::Abs(Post.pose.position.y) == 14.f && Post.pose.position.z == 11.f);
    }
    TestEqual(TEXT("The custom bridge retains both outposts"), GuardPosts, 2);
    const auto Illusionist = std::ranges::find(Scenario.officers, battle::MagicSchool::Illusion,
        &battle::OfficerSpec::magic_school);
    if (TestTrue(TEXT("The custom bridge keeps its illusionist"), Illusionist != Scenario.officers.end()))
    {
        const auto Unit = std::ranges::find(Scenario.units, Illusionist->unit, &battle::UnitSpec::id);
        TestTrue(TEXT("The custom illusionist keeps the original corner deck position"),
            Unit != Scenario.units.end() && Unit->pose.position.x > 60.f && Unit->pose.position.y == -14.f &&
            Unit->pose.position.z == 11.f);
    }
    CheckSinenaBoard(*this, Preset, {}, false);

    FRegimentFieldScenery Exterior;
    const auto Site = RegimentRingMapSceneryFor(Preset.Id, Preset.Terrain);
    AddRegimentRingExteriorScenery(Exterior, Site, {15000., 8000.}, [](const FVector2D&) { return 0.; });
    TestTrue(TEXT("Custom Sinena terrain has no Elagon skyline"), Exterior.Instances.IsEmpty());
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFirstEncounterTest, "RegimentBattle.Mission.FirstEncounter",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFirstEncounterTest::RunTest(const FString&)
{
    const auto Catalog = RegimentGameModules::PlayablePresets(MagicalMedievalEraId, FString{});
    const auto* Item = Catalog.FindByPredicate([](const auto& Entry) { return Entry.Id == MissionFirstEncounterId; });
    FMissionPreset Preset;
    FText Error;
    if (!TestTrue(TEXT("First Encounter appears in the magical era battle menu"),
        Item && Item->bHistorical && !Item->bPlayableExercise &&
            RegimentGameModules::LoadPlayable(MagicalMedievalEraId, FString{}, *Item, Preset, Error)))
        return false;

    TestTrue(TEXT("The mission starts directly as a regular battle"),
        Preset.StartsInBattle() && Preset.Objective.Goal == EMissionGoal::Eliminate &&
            RegimentMissionPresets::Validate(Preset, Error));
    TestTrue(TEXT("The human column meets the elves"),
        Preset.Era.BlueFaction == TEXT("humans") && Preset.Era.OrangeFaction == TEXT("elves"));
    const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
    auto World = battle::CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("The encounter deploys successfully"), bool(World)))
        return false;
    const auto& Setup = *Scenario.command_setup;
    const auto HasOpeningOrder = [&](int32 Team, battle::command::TaskKind Kind)
    {
        const auto Army = std::ranges::find_if(Setup.hierarchy.nodes, [Team](const auto& Node)
            { return Node.level == battle::command::Level::Army && Node.team == Team; });
        return Army != Setup.hierarchy.nodes.end() && std::ranges::any_of(Setup.missions, [&](const auto& Task)
            { return Task.recipient == Army->id && Task.action == Kind; });
    };
    TestTrue(TEXT("Humans begin marching and elves are assigned to attack"),
        !Scenario.rules.meeting_engagement && HasOpeningOrder(0, battle::command::TaskKind::MoveToArea) &&
        HasOpeningOrder(1, battle::command::TaskKind::Attack));
    const auto* Front = battle::FindRegiment(World.value, {1});
    const auto* Center = battle::FindRegiment(World.value, {2});
    const auto* Rear = battle::FindRegiment(World.value, {3});
    if (!TestTrue(TEXT("Three human infantry companies form the marching column"), Front && Center && Rear))
        return false;
    TestTrue(TEXT("The human infantry starts in narrow ranks along one line"),
        Front->formation.columns <= 4 && Center->formation.columns <= 4 && Rear->formation.columns <= 4 &&
        Front->pose.position.x > Center->pose.position.x + 8.f && Center->pose.position.x > Rear->pose.position.x + 8.f &&
        FMath::Abs(Front->pose.position.y - Rear->pose.position.y) < 2.f);
    TestFalse(TEXT("The column travels without a ring or automatically assigned mages"),
        std::ranges::any_of(Scenario.officers, [](const auto& Officer)
            { return Officer.magic_circle || Officer.magic_school != battle::MagicSchool::None; }));
    int32 Companies[2] = {}, Soldiers[2] = {};
    for (const auto& Regiment : World.value.regiments)
    {
        const auto Slot = MissionAuthoredRegimentSlot(Regiment.id);
        if (Slot == INDEX_NONE)
            continue;
        ++Companies[Regiment.team];
        Soldiers[Regiment.team] += int32(Regiment.units.size()) - Preset.Roster[Slot].CommandStaffCount();
    }
    TestTrue(TEXT("At least ten companies per army with a larger elven force"),
        Companies[0] >= 10 && Companies[1] >= 10 && Soldiers[1] > Soldiers[0]);

    bool Approaches[3] = {};
    for (const auto& Regiment : World.value.regiments)
    {
        if (Regiment.team != 1)
            continue;
        const auto TowardColumn = Center->pose.position - Regiment.pose.position;
        if (battle::Dot(battle::Forward(Regiment.pose.yaw), TowardColumn) <= 0.f)
            continue;
        if (TowardColumn.y > 18.f)
            Approaches[0] = true;
        else if (TowardColumn.y < -18.f)
            Approaches[2] = true;
        else if (TowardColumn.x < -18.f)
            Approaches[1] = true;
    }
    TestTrue(TEXT("Elves face the human column from three separate directions"), Approaches[0] && Approaches[1] && Approaches[2]);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentThirdOutpostTimerTest, "RegimentBattle.Mission.ThirdOutpostTimer",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentThirdOutpostTimerTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!TestTrue(TEXT("The selectable Drikkh outpost loads"),
        RegimentMissionPresets::LoadBuiltIn(CurrentPlayableMissionId(MissionThirdOutpostId), Preset)))
        return false;
    TestEqual(TEXT("The siege allows fifteen minutes to reach the inner line"), Preset.Objective.TimeLimitSeconds, 900);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionScenarioTest, "RegimentBattle.MissionRoster",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionScenarioTest::RunTest(const FString& Parameters)
{
    auto Roster = MakeDefaultMissionRoster();
    TestEqual(TEXT("Default infantry strength includes three command figures"), Roster[0].Total(), 50);
    TestEqual(TEXT("Untrusted infantry counts respect the total cap"), FMissionRosterEntry{77, 20, 100}.Total(), 100);
    Roster[0] = {12, 4};
    Roster[1] = {8, 2};
    Roster[6] = {17, 3};
    Roster[7] = {4, 0};
    std::vector<battle::MarchRegiment> Companies;
    for (int32 Side = 0; Side < 2; ++Side)
    for (int32 Index = 0; Index < MissionRegimentsPerTeam; ++Index)
    {
        const auto Id = Side * MissionRegimentsPerTeam + Index + 1;
        const float Y = battle::MarchCrossings[Index / 2].y;
        const float X = (Side == 0 ? -1.f : 1.f) * (Index % 2 == 0 ? 9.f : 20.f);
        Companies.push_back({{uint64(Id)}, Side, {{X, Y, 0}, Side == 0 ? 0.f : battle::Pi}});
    }

    const auto Scenario = BuildMissionBattle(Roster, Companies);
    const auto Result = battle::CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("BattleCore accepts the deployed mission"), bool(Result)) ||
        !TestTrue(TEXT("Mission enables hierarchical command"), Result.value.command_state.has_value()))
        return false;
    const auto& World = Result.value;
    const auto& Hierarchy = World.command_state->hierarchy;
    const auto CheckRallyStations = [this](const battle::World& Battle)
    {
        const battle::GridNavigationService Navigation(
            Battle.scenario.obstacles, 1.f, 121, 77, {-60.f, -38.f, 0.f});
        for (const auto& Regiment : Battle.regiments)
        {
            const auto Rally = Regiment.rally_point;
            const float Rearward = Regiment.team == 0 ? -Rally.x : Rally.x;
            const int32 Index = int32(Regiment.id.value - 1) % MissionRegimentsPerTeam;
            const auto& Crossing = battle::MarchCrossings[Index / 2];
            TestTrue(TEXT("Rally station is well behind the river on the regiment's original bank"),
                Rearward > battle::MarchHalfWidth * .6f);
            TestTrue(TEXT("Rally station leaves the crossing lane"),
                FMath::Abs(Rally.y - Crossing.y) > Crossing.half_width);

            const auto Footprint = battle::Footprint(Regiment);
            const battle::Pose RallyPose{Rally, Regiment.team == 0 ? 0.f : battle::Pi};
            TestTrue(TEXT("The whole regiment fits at its rally station"),
                Navigation.CanTraverse(RallyPose, RallyPose, Footprint));
            const auto Path = Navigation.FindPath({Regiment.pose, Rally, Footprint});
            TestTrue(TEXT("The starting formation can reach its rally station"),
                Path.status == battle::Status::Ok && !Path.waypoints.empty() &&
                Path.waypoints.back().position == Rally);

            if (Index % 2 != 0)
            {
                const auto* Partner = battle::FindRegiment(Battle, {Regiment.id.value - 1});
                if (Partner)
                    TestTrue(TEXT("The two regiments have separate rally stations"),
                        FMath::Abs(Rally.y - Partner->rally_point.y) >
                            (Footprint.width_m + battle::Footprint(*Partner).width_m) * .5f);
            }
        }
    };
    CheckRallyStations(World);
    TestEqual(TEXT("Twelve campaign regiments become tactical regiments"), int32(World.regiments.size()), 12);
    TestEqual(TEXT("All fighters, six group commanders and two generals appear"), int32(World.units.size()), 470);
    TestEqual(TEXT("Twelve regiment, six group and two army nodes"), int32(Hierarchy.nodes.size()), 20);
    TestEqual(TEXT("Twenty-four support roles assigned"), int32(Hierarchy.support.size()), 24);
    using namespace battle::command;
    const auto FindNode = [&](NodeId Id)
    {
        return std::find_if(Hierarchy.nodes.begin(), Hierarchy.nodes.end(),
            [&](const auto& Node) { return Node.id == Id; });
    };
    const battle::GridNavigationService NavigationAtDeployment(
        Scenario.obstacles, 1.f, 121, 77, {-60.f, -38.f, 0.f});
    int32 Generals = 0;
    for (const auto& Node : Hierarchy.nodes)
    {
        if (Node.level != Level::Army)
            continue;
        ++Generals;
        TestFalse(TEXT("General commands at the army root"), bool(Node.parent));
        TestEqual(TEXT("General directly commands all three groups"), int32(Node.children.size()), 3);
        const auto Officer = std::find_if(World.officers.begin(), World.officers.end(),
            [&](const auto& Record) { return Record.id == Node.commander; });
        const auto* Figure = Officer == World.officers.end() ? nullptr : battle::FindUnit(World, Officer->unit);
        if (TestNotNull(TEXT("General's officer record refers to a real figure"), Figure))
        {
            TestTrue(TEXT("General is an independent, living, mounted figure"),
                !Figure->regiment && Figure->alive && Figure->troop == battle::UnitTroop::Mounted);
            TestEqual(TEXT("General belongs to the army's side"), battle::UnitTeam(World, *Figure), Node.team);
            TestTrue(TEXT("General starts on passable terrain"), NavigationAtDeployment.CanTraverse(
                Figure->pose, Figure->pose, {.75f, 1.65f}));
        }
        const auto ArmyMission = std::find_if(Scenario.command_setup->missions.begin(),
            Scenario.command_setup->missions.end(), [&](const auto& Task) { return Task.recipient == Node.id; });
        TestTrue(TEXT("Opening mission is assigned to the General"),
            ArmyMission != Scenario.command_setup->missions.end() &&
            ArmyMission->action == TaskKind::Attack && ArmyMission->status == TaskStatus::Active);
    }
    TestEqual(TEXT("One General leads each army"), Generals, 2);
    TestEqual(TEXT("Only the two armies receive opening missions"), int32(Scenario.command_setup->missions.size()), 2);
    for (int32 Index = 0; Index < MissionRegimentCount; ++Index)
    {
        const auto* Regiment = battle::FindRegiment(World, {uint64(Index + 1)});
        if (!TestNotNull(TEXT("March regiment ID survives deployment"), Regiment))
            return false;
        TestEqual(TEXT("This roster is deployed once"), int32(Regiment->units.size()),
            Roster[Index].Total());
        int32 Archers = 0, Spears = 0, Riders = 0;
        for (auto Id : Regiment->units)
        {
            const auto* Unit = battle::FindUnit(World, Id);
            Archers += Unit->archer ? 1 : 0;
            if (Unit->troop == battle::UnitTroop::Spearman)
            {
                ++Spears;
                TestTrue(TEXT("Spear uses a longer melee range"), !Unit->archer && Unit->weapon.range > 2.5f);
            }
            if (Unit->troop == battle::UnitTroop::Mounted)
            {
                ++Riders;
                TestTrue(TEXT("Cavalry has its own movement speed"), !Unit->archer && Unit->speed > 6.f);
            }
        }
        const bool bCavalry = Index % MissionRegimentsPerTeam == 5;
        TestEqual(TEXT("Archer count survives transition"), Archers, bCavalry ? 0 : Roster[Index].Archers);
        TestEqual(TEXT("Spearman count survives transition"), Spears, bCavalry ? 0 : Roster[Index].Spearmen);
        TestEqual(TEXT("Cavalry deploys in its own regiment, including its command staff"),
            Riders, bCavalry ? int32(Regiment->units.size()) : 0);
        for (const auto& Officer : World.officers)
        {
            const auto* Figure = battle::FindUnit(World, Officer.unit);
            if (Figure && Figure->regiment == Regiment->id)
                TestEqual(TEXT("The officer, standard bearer and musician travel with their regiment"),
                    Figure->troop == battle::UnitTroop::Mounted, bCavalry);
        }
        TestEqual(TEXT("Only a subset of archers is detached"), Regiment->skirmisher_count,
            uint32(FMath::Min(3, Archers / 2)));
    }
    for (const auto& Node : Hierarchy.nodes)
    {
        if (Node.level != Level::Group)
            continue;
        const auto Parent = FindNode(Node.parent);
        TestTrue(TEXT("Each group reports to its own general"), Parent != Hierarchy.nodes.end() &&
            Parent->level == Level::Army && Parent->team == Node.team &&
            std::ranges::find(Parent->children, Node.id) != Parent->children.end());
        if (!Node.children.empty())
        {
            const auto Lane = (Node.children.front().value - 1) % MissionRegimentsPerTeam / 2;
            const std::array ExpectedRoles = {SectorRole::LeftFlank, SectorRole::Center, SectorRole::RightFlank};
            TestTrue(TEXT("Group wing follows its own army's direction of advance"),
                Node.sector_role == ExpectedRoles[Node.team == 0 ? Lane : 2 - Lane]);
        }
        TestEqual(TEXT("Each group commands two regiments"), int32(Node.children.size()), 2);
        const auto Officer = std::find_if(World.officers.begin(), World.officers.end(),
            [&](const auto& Record) { return Record.id == Node.commander; });
        if (Officer == World.officers.end())
            return false;
        const auto* Figure = battle::FindUnit(World, Officer->unit);
        TestFalse(TEXT("Group commander is a separate figure"), bool(Figure->regiment));
        TestEqual(TEXT("Group commander has the correct team"), battle::UnitTeam(World, *Figure), Node.team);
        const bool bCommandsCavalry = std::ranges::any_of(Node.children, [](const auto Child)
        {
            return Child.value == 6 || Child.value == 12;
        });
        TestEqual(TEXT("A group commander with a cavalry regiment rides separately"),
            Figure->troop == battle::UnitTroop::Mounted, bCommandsCavalry);
    }
    for (const auto& Unit : World.units)
    for (const auto& Obstacle : Scenario.obstacles)
    {
        if (!battle::TerrainBlocksMovement(Obstacle))
            continue;
        const auto P = Unit.pose.position;
        TestFalse(TEXT("No figure starts in open water"),
            P.x > Obstacle.min_x && P.x < Obstacle.max_x &&
            P.y > Obstacle.min_y && P.y < Obstacle.max_y);
    }
    auto MountedOnlyRoster = Roster;
    MountedOnlyRoster[0].bCavalry = true;
    MountedOnlyRoster[0].Mounted = 15;
    MountedOnlyRoster[1].bCavalry = true;
    MountedOnlyRoster[1].Mounted = MissionMaxSpecialists;
    const auto MountedOnlyWorld = battle::CreateWorld(BuildMissionBattle(MountedOnlyRoster, Companies), 42);
    if (!TestTrue(TEXT("Mounted-only regiment deploys"), bool(MountedOnlyWorld)))
        return false;
    const auto* MountedOnly = battle::FindRegiment(MountedOnlyWorld.value, {1});
    TestEqual(TEXT("Command staff ride in a wholly mounted regiment"), int32(MountedOnly->units.size()), 18);
    TestTrue(TEXT("A wholly mounted regiment marches faster"), MountedOnly->speed > 5.f);
    TestTrue(TEXT("Ordinary horses get at least 1.8 m between riders in battle"),
        MountedOnly->formation.spacing_m >= 1.8f);
    const auto MountedOpening = MakeMissionOpening(MountedOnlyRoster, battle::MarchTerrain::River);
    const auto MarchHorse = std::ranges::find(MountedOpening, battle::RegimentId{1}, &battle::MarchRegiment::id);
    TestTrue(TEXT("The same spacing applies on the march"), MarchHorse != MountedOpening.end() &&
        MarchHorse->formation.spacing_m >= 1.8f);
    const auto HasMountedUnit = [&](battle::UnitId Id)
    {
        const auto* Unit = battle::FindUnit(MountedOnlyWorld.value, Id);
        return Unit && Unit->troop == battle::UnitTroop::Mounted;
    };
    TestTrue(TEXT("No dismounted member slows the mounted regiment"),
        std::all_of(MountedOnly->units.begin(), MountedOnly->units.end(), HasMountedUnit));
    CheckRallyStations(MountedOnlyWorld.value);
    const auto OpenFieldOpening = MakeMissionOpening(MountedOnlyRoster, battle::MarchTerrain::OpenField);
    const auto OpenFieldHorse = std::ranges::find(OpenFieldOpening, battle::RegimentId{2}, &battle::MarchRegiment::id);
    TestTrue(TEXT("A large open-field cavalry regiment keeps more than five files"),
        OpenFieldHorse != OpenFieldOpening.end() && OpenFieldHorse->formation.columns > 5);
    const auto* MaximumMounted = battle::FindRegiment(MountedOnlyWorld.value, {2});
    TestTrue(TEXT("Maximum mounted strength fits the river crossings"),
        battle::Footprint(*MaximumMounted).width_m < 2.f * battle::MarchCrossings.front().half_width);

    for (auto& Entry : Roster)
        Entry = {MissionMaxSwords, MissionMaxSpecialists - MissionMaxSwords};
    const auto LargeResult = battle::CreateWorld(BuildMissionBattle(Roster, Companies), 42);
    if (!TestTrue(TEXT("The maximum two-army roster deploys"), bool(LargeResult)))
        return false;
    TestEqual(TEXT("Maximum roster includes all independent commanders"), int32(LargeResult.value.units.size()), 1208);
    CheckRallyStations(LargeResult.value);
    const battle::GridNavigationService Navigation(
        LargeResult.value.scenario.obstacles, 1.f, 121, 77, {-60.f, -38.f, 0});
    for (const auto& Regiment : LargeResult.value.regiments)
    {
        const auto Footprint = battle::Footprint(Regiment);
        TestTrue(TEXT("A full-strength regiment can still cross the ford"),
            Navigation.CanTraverse({{-18, 0, 0}, 0}, {{18, 0, 0}, 0}, Footprint));
        TestTrue(TEXT("A full-strength regiment still deploys on land"),
            Navigation.CanTraverse(Regiment.pose, Regiment.pose, Footprint));
    }
    const std::array<battle::MarchRegiment, 2> ObliqueFord{{
        {{1}, 0, {{0, 0, 0}, 0}},
        {{7}, 1, {{10, .5f, 0}, battle::Pi}},
    }};
    const auto ObliqueResult = battle::CreateWorld(BuildMissionBattle(Roster, ObliqueFord), 42);
    if (!TestTrue(TEXT("Oblique contact on a crossing deploys"), bool(ObliqueResult)))
        return false;
    const auto& ForwardRegiment = ObliqueResult.value.regiments.front();
    const auto FordPath = Navigation.FindPath({ForwardRegiment.pose, {-18.f, 0.f, 0.f},
        battle::Footprint(ForwardRegiment)});
    TestTrue(TEXT("Maximum-strength regiment can exit the crossing after oblique contact"),
        FordPath.status == battle::Status::Ok);
    auto BehindEnemyLines = ObliqueFord;
    BehindEnemyLines[0].pose.position = {13.f, 0.f, 0.f};
    BehindEnemyLines[1].pose.position = {-13.f, 0.f, 0.f};
    const auto CrossedResult = battle::CreateWorld(BuildMissionBattle(FMissionRoster{}, BehindEnemyLines), 42);
    if (!TestTrue(TEXT("Regiments can start tactical play on the opposing bank"), bool(CrossedResult)))
        return false;
    CheckRallyStations(CrossedResult.value);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAuthoredMissionTest, "RegimentBattle.AuthoredMission",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAuthoredMissionTest::RunTest(const FString& Parameters)
{
    auto Roster = MakeDefaultMissionRoster();
    for (auto& Entry : Roster)
        Entry.bEnabled = false;
    constexpr int32 BlueIndex = 1;
    constexpr int32 OrangeIndex = MissionRegimentCount - 1;
    Roster[BlueIndex].bEnabled = true;
    Roster[BlueIndex].Group = 3;
    Roster[BlueIndex].StartX = -42.5f;
    Roster[BlueIndex].StartY = -18.25f;
    Roster[BlueIndex].Swords = 7;
    Roster[BlueIndex].Archers = 5;
    Roster[BlueIndex].Spearmen = 4;
    Roster[OrangeIndex].bEnabled = true;
    Roster[OrangeIndex].Group = 1;
    Roster[OrangeIndex].StartX = 43.25f;
    Roster[OrangeIndex].StartY = 19.5f;
    Roster[OrangeIndex].Mounted = 13;

    constexpr auto Terrain = battle::MarchTerrain::OpenField;
    const auto Opening = MakeMissionOpening(Roster, Terrain);
    if (!TestEqual(TEXT("March contains only the enabled slots"), int32(Opening.size()), 2))
        return false;
    TestEqual(TEXT("Blue keeps its stable slot number"), Opening.front().id.value, uint64(BlueIndex + 1));
    TestEqual(TEXT("Orange keeps its stable slot number"), Opening.back().id.value, uint64(OrangeIndex + 1));
    const battle::Vec3 BlueStart{-42.5f, -18.25f, 0.f};
    const battle::Vec3 OrangeStart{43.25f, 19.5f, 0.f};
    TestTrue(TEXT("March starts at the authored positions"),
        Opening.front().pose.position == BlueStart && Opening.back().pose.position == OrangeStart);

    battle::MarchMission March(Opening, Terrain);
    for (int32 Tick = 0; Tick < 450 && !March.EnemyFound(); ++Tick)
        March.Step(.05f);
    if (!TestTrue(TEXT("Sparse armies in different original lanes can discover each other"), March.EnemyFound()))
        return false;
    TestFalse(TEXT("A disabled blue slot cannot receive a march flag"),
        March.SetWaypoint({1}, March.Regiments().back().pose.position));
    if (!TestTrue(TEXT("The enabled blue slot can receive a march flag"),
        March.SetWaypoint(Opening.front().id, March.Regiments().back().pose.position)))
        return false;
    for (int32 Tick = 0; Tick < 150 && !March.Encounter(); ++Tick)
        March.Step(.05f);
    if (!TestTrue(TEXT("The sparse march can enter tactical contact"), bool(March.Encounter())))
        return false;
    const auto Contact = battle::CreateWorld(BuildMissionBattle(Roster, March.Regiments(), Terrain), 42);
    if (!TestTrue(TEXT("BattleCore accepts the sparse encounter"), bool(Contact)))
        return false;
    TestEqual(TEXT("Both active regiments survive the march handoff"), int32(Contact.value.regiments.size()), 2);

    const auto Scenario = BuildMissionBattle(Roster, Opening, Terrain, EMissionDeployment::AuthoredStart);
    const auto Result = battle::CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("BattleCore accepts direct deployment"), bool(Result)) ||
        !TestTrue(TEXT("The authored mission has hierarchical command"), Result.value.command_state.has_value()))
        return false;
    const auto& World = Result.value;
    const auto* Blue = battle::FindRegiment(World, {uint64(BlueIndex + 1)});
    const auto* Orange = battle::FindRegiment(World, {uint64(OrangeIndex + 1)});
    if (!TestNotNull(TEXT("Blue regiment deployed"), Blue) || !TestNotNull(TEXT("Orange regiment deployed"), Orange))
        return false;
    TestTrue(TEXT("Direct deployment retains passable fractional starts"),
        Blue->pose.position == BlueStart && Orange->pose.position == OrangeStart);
    TestEqual(TEXT("Authored infantry and support strength reaches the battlefield"), int32(Blue->units.size()), 19);
    TestEqual(TEXT("Authored mounted and support strength reaches the battlefield"), int32(Orange->units.size()), 16);
    TestEqual(TEXT("Only occupied groups and their generals deploy"), int32(World.units.size()), 39);
    const auto& Nodes = World.command_state->hierarchy.nodes;
    TestEqual(TEXT("Two regiments, two nonempty groups and two armies"), int32(Nodes.size()), 6);
    const auto ChildOfGroup = [&](int32 Index, int32 Group)
    {
        const auto Id = battle::command::NodeId{uint64(Index + 1)};
        const auto Node = std::ranges::find(Nodes, Id, &battle::command::CommandNode::id);
        const int32 Team = Index / MissionRegimentsPerTeam;
        return Node != Nodes.end() &&
            Node->parent.value == uint64(MissionRegimentCount + Team * MissionGroupsPerTeam + Group);
    };
    TestTrue(TEXT("The blue regiment reports to its authored group"), ChildOfGroup(BlueIndex, 3));
    TestTrue(TEXT("The orange regiment reports to its authored group"), ChildOfGroup(OrangeIndex, 1));

    for (int32 Index = 0; Index < MissionRegimentsPerTeam; ++Index)
    {
        Roster[Index].bEnabled = true;
        Roster[Index].Group = 2;
    }
    const auto ConcentratedOpening = MakeMissionOpening(Roster, Terrain);
    const auto Concentrated = battle::CreateWorld(
        BuildMissionBattle(Roster, ConcentratedOpening, Terrain, EMissionDeployment::AuthoredStart), 42);
    if (!TestTrue(TEXT("A commander accepts six regiments in one group"), bool(Concentrated)) ||
        !TestTrue(TEXT("Concentrated deployment has hierarchical command"), Concentrated.value.command_state.has_value()))
        return false;
    const auto& ConcentratedNodes = Concentrated.value.command_state->hierarchy.nodes;
    const auto Center = std::ranges::find(ConcentratedNodes, battle::command::NodeId{MissionRegimentCount + 2},
        &battle::command::CommandNode::id);
    if (TestTrue(TEXT("The blue center is present"), Center != ConcentratedNodes.end()))
        TestEqual(TEXT("All six regiments report to the same commander"), int32(Center->children.size()), 6);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHistoricalCavalryTest, "RegimentBattle.Mission.HistoricalCavalry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHistoricalCavalryTest::RunTest(const FString&)
{
    const auto Build = [&](const FGuid& Id)
    {
        FMissionPreset Preset;
        if (!TestTrue(TEXT("Historical cavalry preset loads"), RegimentMissionPresets::LoadBuiltIn(Id, Preset)))
            return battle::Scenario{};
        TestFalse(TEXT("The scaled cavalry deployment fits"), FindInvalidScaledDeployment(Preset).IsSet());
        auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
        TestTrue(TEXT("The battle world accepts its cavalry profiles"), bool(battle::CreateWorld(Scenario, 42)));
        return Scenario;
    };
    const auto Count = [](const battle::Scenario& Scenario, battle::RegimentId Id, auto Predicate)
    {
        return std::ranges::count_if(Scenario.units, [&](const auto& Unit) {
            return Unit.regiment == Id && Predicate(Unit);
        });
    };
    const auto Kalka = Build(FGuid(0xBDCCF79A, 0x853D4A07, 0x920E1FAF, 0x8D6CB005));
    for (const battle::RegimentId Id : {battle::RegimentId{7}, battle::RegimentId{8}, battle::RegimentId{10}})
    {
        const auto Line = std::ranges::find(Kalka.regiments, Id, &battle::RegimentSpec::id);
        TestTrue(TEXT("The Mongol bow wing starts in open order"),
            Line != Kalka.regiments.end() && Line->formation.shape == battle::FormationShape::OpenOrder);
        TestTrue(TEXT("The wing fields mounted archers with ammunition"),
            Count(Kalka, Id, [](const auto& Unit) { return battle::IsMountedBow(Unit) && Unit.ammunition > 0; }) > 3);
    }
    const auto Peipus = Build(FGuid(0x8E7D530F, 0x47E5433E, 0x92ED12CA, 0x13FD89C8));
    const auto Wedge = std::ranges::find(Peipus.regiments, battle::RegimentId{7}, &battle::RegimentSpec::id);
    TestTrue(TEXT("The Livonian heavy cavalry starts in a wedge"),
        Wedge != Peipus.regiments.end() && Wedge->formation.shape == battle::FormationShape::Wedge &&
        Count(Peipus, {7}, [](const auto& Unit) { return Unit.cavalry == battle::CavalryClass::Heavy; }) > 3);
    for (const battle::RegimentId Id : {battle::RegimentId{4}, battle::RegimentId{10}})
        TestTrue(TEXT("The opposing flanks field light cavalry"),
            Count(Peipus, Id, [](const auto& Unit) { return Unit.cavalry == battle::CavalryClass::Light; }) > 3);
    const auto Waterloo = Build(FGuid(0x7E801C0A, 0x1E9941BD, 0x983E0DFE, 0x4DC07B33));
    TestTrue(TEXT("Waterloo ordinary cavalry deploys with more room"), std::ranges::any_of(Waterloo.regiments,
        [&](const auto& Regiment) { return Regiment.formation.spacing_m >= 1.8f &&
            Count(Waterloo, Regiment.id, [](const auto& Unit) { return Unit.troop == battle::UnitTroop::Mounted; }) > 3; }));
    const auto Dorylaeum = Build(FGuid(0x115D6F1C, 0x63C940E8, 0x8FE9C6BD, 0x3E612001));
    TestTrue(TEXT("A separate camel detachment uses the mounted combat simulation"),
        Count(Dorylaeum, {11}, [](const auto& Unit) {
            return Unit.name == TCHAR_TO_UTF8(TEXT("Верблюжьи всадники")) && Unit.troop == battle::UnitTroop::Mounted;
        }) > 3);
    using Figure = ERegimentHistoricalFigure;
    const auto Camel = BuildRegimentHistoricalMount(Figure::CamelRider);
    const auto Horse = BuildRegimentHistoricalMount(Figure::LivonianKnight);
    TestTrue(TEXT("The camel has its own taller neck, body, and riding position"),
        Camel.Bounds.IsValid && Horse.Bounds.IsValid && Camel.Bounds.Max.Z > 210.0 &&
        RegimentHistoricalRiderTack(Figure::CamelRider).Seat.Z >
        RegimentHistoricalRiderTack(Figure::LivonianKnight).Seat.Z);
    TestTrue(TEXT("The camel also renders as a baked mounted figure"),
        BuildRegimentHistoricalProxy(Figure::CamelRider).Bounds.Max.Z > Camel.Bounds.Max.Z);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentZombieCommandTest, "RegimentBattle.Mission.ZombieCommand",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentZombieCommandTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!TestTrue(TEXT("The magical medieval module opens"), RegimentGameModules::OpenPlayable(TEXT("magical_medieval"), Preset)))
        return false;
    Preset.Terrain = battle::MarchTerrain::OpenField;
    Preset.FigureTarget = 0;
    Preset.Era.BlueFaction = TEXT("undead");
    Preset.Era.OrangeFaction = TEXT("humans");
    for (auto& Row : Preset.Roster)
        Row.bEnabled = false;
    Preset.Roster[0] = {23, 0};
    Preset.Roster[0].InfantryProfile = TEXT("undead_zombies");
    Preset.Roster[1] = {19, 0};
    Preset.Roster[1].InfantryProfile = TEXT("undead_plague_zombies");
    Preset.Roster[MissionRegimentsPerTeam] = {20, 0};

    const auto Opening = MakeMissionOpening(Preset);
    const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
    TestTrue(TEXT("The magical era enables automatic magic"), Scenario.rules.automatic_magic);
    TestEqual(TEXT("Battle strength includes two necromancers, three human command figures, two groups, and two armies"),
        MissionFigureCount(Preset.Roster), 23 + 19 + 20 + 2 + 3 + 2 + 2);
    TestFalse(TEXT("Classic missions leave automatic magic disabled"),
        BuildMissionBattle(MakeDefaultMissionRoster(), Opening).rules.automatic_magic);
    const auto Created = battle::CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("The battle with both zombie variants creates a world"),
        bool(Created) && Scenario.command_setup.has_value()))
        return false;
    const auto& Hierarchy = Scenario.command_setup->hierarchy;
    for (int32 Index = 0; Index < 2; ++Index)
    {
        const auto& Row = Preset.Roster[Index];
        const battle::RegimentId Id{uint64(Index + 1)};
        const auto Label = [&Row](const TCHAR* Text) { return Row.InfantryProfile + TEXT(" · ") + Text; };
        const auto Company = std::ranges::find(Opening, Id, &battle::MarchRegiment::id);
        const auto Leaf = std::ranges::find(Hierarchy.nodes, Id, &battle::command::CommandNode::regiment);
        if (!TestTrue(Label(TEXT("marches and has a command node")), Company != Opening.end() && Leaf != Hierarchy.nodes.end()))
            continue;
        TestEqual(Label(TEXT("reports one command figure")), Row.CommandStaffCount(), 1);
        TestEqual(Label(TEXT("march size includes troops and one commander")), int32(Company->figure_count), Row.Swords + 1);
        TestEqual(Label(TEXT("keeps all troops and adds one commander")),
            int32(std::ranges::count(Scenario.units, Id, &battle::UnitSpec::regiment)), Row.Swords + 1);
        TestFalse(Label(TEXT("has no standard bearer or musician")),
            std::ranges::any_of(Hierarchy.support, [&](const auto& Support) { return Support.command == Leaf->id; }));
        TestTrue(Label(TEXT("has no succession candidates")), Leaf->succession.empty());
        const auto IsEmbedded = [&](const battle::OfficerSpec& Officer)
        {
            const auto Unit = std::ranges::find(Scenario.units, Officer.unit, &battle::UnitSpec::id);
            return Unit != Scenario.units.end() && Unit->regiment == Id;
        };
        TestEqual(Label(TEXT("has one embedded officer")), int32(std::ranges::count_if(Scenario.officers, IsEmbedded)), 1);
        const auto Commander = std::ranges::find(Scenario.officers, Leaf->commander, &battle::OfficerSpec::id);
        if (!TestTrue(Label(TEXT("embedded commander has no school")), Commander != Scenario.officers.end() &&
            IsEmbedded(*Commander) && Commander->magic_school == battle::MagicSchool::None))
            continue;
        TestEqual(Label(TEXT("commander has no mana")), battle::AvailableMana(Created.value, Commander->unit), 0);
        TestTrue(Label(TEXT("necromancer can issue tactical orders to the regiment")),
            battle::CanCommandRegiment(Created.value, Commander->unit, Id));

        const auto Ally = std::ranges::find(Scenario.officers,
            battle::OfficerId{uint64((1 - Index) * MissionCommandStaffCount + 1)}, &battle::OfficerSpec::id);
        if (!TestTrue(Label(TEXT("has another allied regiment commander")), Ally != Scenario.officers.end()))
            continue;
        auto AfterCasualty = Created.value;
        auto* Fallen = battle::FindUnit(AfterCasualty, Commander->unit);
        if (!TestNotNull(Label(TEXT("necromancer is in the world")), Fallen))
            continue;
        Fallen->alive = false;
        Fallen->health = 0.f;
        Fallen->control = battle::ControlMode::Dead;
        TestFalse(Label(TEXT("another officer cannot assume temporary command after the necromancer falls")),
            battle::CanTemporarilyCommandRegiment(AfterCasualty, Ally->unit, Id));
        battle::FindRegiment(AfterCasualty, Id)->disallow_temporary_command = false;
        TestTrue(Label(TEXT("the allied officer is eligible when temporary command is permitted")),
            battle::CanTemporarilyCommandRegiment(AfterCasualty, Ally->unit, Id));
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionMonstersTest, "RegimentBattle.Mission.Monsters",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionMonstersTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    Preset.Terrain = battle::MarchTerrain::OpenField;
    Preset.Field = {144, 104};
    Preset.bDirectDeployment = true;
    Preset.FigureTarget = 0;
    Preset.Era.Id = TEXT("magical_medieval");
    Preset.Era.Version = 1;
    Preset.Era.BlueFaction = TEXT("orcs");
    Preset.Era.OrangeFaction = TEXT("elves");
    for (auto& Row : Preset.Roster)
        Row.bEnabled = false;
    Preset.Roster[0] = {4, 0};
    Preset.Roster[0].InfantryProfile = TEXT("orc_trolls");
    Preset.Roster[1] = {5, 0};
    Preset.Roster[1].bCavalry = true;
    Preset.Roster[1].Mounted = 5;
    Preset.Roster[1].MountedProfile = TEXT("orc_cavalry");
    Preset.Roster[2] = Preset.Roster[1];
    Preset.Roster[2].MountedProfile = TEXT("orc_veteran_cavalry");
    Preset.Roster[3] = {1, 0};
    Preset.Roster[3].Platform = battle::BattlePlatform::Catapult;
    Preset.Roster[6] = {5, 0};
    Preset.Roster[6].bCavalry = true;
    Preset.Roster[6].Mounted = 5;
    Preset.Roster[6].MountedProfile = TEXT("elf_cavalry");
    Preset.Individuals[0][0].Kind = EMissionIndividualKind::Troll;

    const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
    const auto Created = battle::CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("The mission validates with both legacy and individual trolls"), bool(Created)))
        return false;
    const auto& World = Created.value;
    int32 Trolls = 0;
    for (const auto& Unit : World.units)
    {
        if (Unit.monster_kind != battle::MonsterKind::Troll)
            continue;
        ++Trolls;
        const auto* Regiment = battle::FindRegiment(World, Unit.regiment);
        TestTrue(TEXT("Each troll has its own autonomous regiment"),
            Regiment && Regiment->units.size() == 1 && Regiment->autonomous_single_figure &&
            Regiment->disallow_temporary_command);
        TestTrue(TEXT("Trolls have no command figure"),
            std::ranges::find(World.officers, Unit.id, &battle::OfficerSpec::unit) == World.officers.end());
        TestTrue(TEXT("Trolls have no command node"), Scenario.command_setup &&
            std::ranges::find(Scenario.command_setup->hierarchy.nodes, Unit.regiment,
                &battle::command::CommandNode::regiment) == Scenario.command_setup->hierarchy.nodes.end());
    }
    TestEqual(TEXT("All four legacy trolls and one individual troll are retained"), Trolls, 5);
    TestEqual(TEXT("The orc catapult is the siege lizard"), int32(std::ranges::count(
        World.units, battle::MonsterKind::SiegeLizard, &battle::UnitState::monster_kind)), 1);
    for (uint64 Id : {2, 3, 7})
    {
        const auto* Regiment = battle::FindRegiment(World, {Id});
        if (TestNotNull(TEXT("The cavalry regiment is present"), Regiment))
            TestEqual(TEXT("Orc aurochs have 3 m spacing and elves retain 4.1 m"), Regiment->formation.spacing_m,
                Id == 7 ? 4.1f : 3.f);
    }
    return !HasAnyErrors();
}
#endif
