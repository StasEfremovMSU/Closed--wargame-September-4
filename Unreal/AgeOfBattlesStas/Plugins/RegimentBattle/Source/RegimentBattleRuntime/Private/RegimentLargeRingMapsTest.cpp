#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include <algorithm>
#include "Algo/Count.h"
#include "Algo/Find.h"
#include "Misc/Paths.h"
#include "RegimentGameModules.h"
#include "RegimentMissionProgress.h"
#include "RegimentMissionScenario.h"
#include "RegimentOfficerOrders.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Formation.h"
#include "battle/Control.h"
#include "battle/Magic.h"
#include "battle/FortressSiege.h"
#include "battle/Simulation.h"
THIRD_PARTY_INCLUDES_END

namespace
{
struct FLargeRingMap
{
    const TCHAR* Label;
    FGuid Id;
    FGuid Source;
    int32 EncounterSeed;
    battle::MarchTerrain Terrain;
    EMissionGoal Goal;
};

const FLargeRingMap LargeRingMaps[] = {
    {TEXT("Copper Road Bridge"), FGuid(0xe4825577, 0xf3ab44c2, 0xa52a7933, 0xc6c2fdea),
        MissionCopperRoadBridgeId, INDEX_NONE, battle::MarchTerrain::River, EMissionGoal::Crossing},
    {TEXT("So-Leyl"), FGuid(0xb3cb25e2, 0x22564b69, 0x862d3f2f, 0x92ac5e03),
        MissionSoLeylId, INDEX_NONE, battle::MarchTerrain::River, EMissionGoal::Crossing},
    {TEXT("Third Outpost"), FGuid(0x6afe0f7c, 0xee7f4aa1, 0xbcf6fd71, 0x2ff0965a),
        MissionThirdOutpostId, INDEX_NONE, battle::MarchTerrain::ThirdOutpost, EMissionGoal::Breakthrough},
    {TEXT("Open field"), FGuid(0x8cccaf88, 0x3c5d4d98, 0x9ccdbb9f, 0xa470c8be),
        MissionRandomEncounterId, 0, battle::MarchTerrain::OpenField, EMissionGoal::Eliminate},
    {TEXT("Hill"), FGuid(0xb5c9ec60, 0xbf994a52, 0xa1a239b4, 0x064f7247),
        MissionRandomEncounterId, 1, battle::MarchTerrain::Hill, EMissionGoal::Eliminate},
    {TEXT("Stone walls"), FGuid(0xd2ae7844, 0xcde4473a, 0xbcafcb43, 0xb8a3fd76),
        MissionRandomEncounterId, 2, battle::MarchTerrain::StoneWalls, EMissionGoal::Eliminate},
};

FString LargeMapTestDirectory()
{
    return FPaths::ProjectSavedDir() / TEXT("LargeRingMapsTest");
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentLargeRingMapMenuTest, "RegimentBattle.LargeRingMaps.Menu",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentLargeRingMapMenuTest::RunTest(const FString&)
{
    const FString Directory = LargeMapTestDirectory();
    const auto Items = RegimentGameModules::PlayablePresets(MagicalMedievalEraId, Directory);
    FMissionPreset Default;
    if (TestTrue(TEXT("The module still opens normally"), RegimentGameModules::OpenPlayable(MagicalMedievalEraId, Default)))
    {
        TestFalse(TEXT("The module default is still an authored selection"), Default.EncounterSeed.IsSet());
        TestTrue(TEXT("The module starts at the large Copper Road Bridge"),
            Default.Id == MissionLargeCopperRoadBridgeId &&
            Default.Field == battle::MarchField{190, 132} && Default.Terrain == battle::MarchTerrain::River);
    }

    const auto Presets = RegimentGameModules::Presets(MagicalMedievalEraId, Directory);
    const auto BuiltIns = RegimentMissionPresets::BuiltIns();
    FMissionPreset Starter;
    TestTrue(TEXT("The module opens with the large Copper Road Bridge in the preset menu"),
        RegimentGameModules::Open(MagicalMedievalEraId, Starter) && Starter.Id == MissionLargeCopperRoadBridgeId);
    for (const FGuid Id : {MissionCopperRoadBridgeId, MissionSoLeylId, MissionThirdOutpostId})
    {
        TestNull(TEXT("The small scenario is absent from play"), Algo::FindBy(Items, Id, &FMissionPresetListItem::Id));
        TestNull(TEXT("The small scenario is absent from the preset menu"), Algo::FindBy(Presets, Id, &FMissionPresetListItem::Id));
        TestNull(TEXT("The small scenario is absent from the built-in choices"), Algo::FindBy(BuiltIns, Id, &FMissionPresetListItem::Id));
        FMissionPreset Legacy;
        TestTrue(TEXT("The original ID still loads its authored geometry"),
            RegimentMissionPresets::LoadBuiltIn(Id, Legacy) &&
            (Legacy.Id == Id || Legacy.HistoricalIdentity == Id));
    }
    for (const FGuid Id : {MissionDaykanId, MissionRandomEncounterId})
        TestNotNull(TEXT("Daykan and Random Encounter stay in the normal module menu"),
            Algo::FindBy(Items, Id, &FMissionPresetListItem::Id));

    TSet<FString> NewNames;
    for (const auto& Map : LargeRingMaps)
    {
        const FString Label(Map.Label);
        const auto* Item = Algo::FindBy(Items, Map.Id, &FMissionPresetListItem::Id);
        if (!TestNotNull(Label + TEXT(" has a standalone menu entry"), Item))
            continue;
        TestEqual(Label + TEXT(" has one menu entry"), int32(Algo::CountIf(Items, [&](const auto& Entry)
        {
            return Entry.Id == Map.Id;
        })), 1);
        TestTrue(Label + TEXT(" has a distinct built-in title"),
            Item->bBuiltIn && !Item->Name.IsEmpty() && !NewNames.Contains(Item->Name));
        NewNames.Add(Item->Name);

        FMissionPreset Preset;
        FText Error;
        if (!TestTrue(Label + TEXT(" loads from its menu entry"),
                RegimentGameModules::LoadPlayable(MagicalMedievalEraId, Directory, *Item, Preset, Error)))
        {
            AddError(Error.ToString());
            continue;
        }
        TestTrue(Label + TEXT(" opens directly into its own tactical terrain"),
            Preset.Id == Map.Id && Preset.IsReadOnly() && Preset.StartsInBattle() && Preset.Terrain == Map.Terrain &&
            Preset.Objective.Goal == Map.Goal);
    }
    return !HasAnyErrors();
}

namespace
{
struct FRegimentStrength
{
    int32 Swords = 0;
    int32 Ranged = 0;
    int32 Spears = 0;
    int32 Mounted = 0;
    int32 Platforms = 0;
    int32 Staff = 0;

    int32 Foot() const { return Swords + Ranged + Spears; }
};

FRegimentStrength CountRegiment(const battle::World& World, battle::RegimentId Id, const TSet<uint64>& Officers,
    const TMap<uint64, battle::RegimentId>& AuthoredCompanies)
{
    FRegimentStrength Strength;
    for (const auto& Unit : World.units)
    {
        const auto* Authored = AuthoredCompanies.Find(Unit.id.value);
        if (!Unit.alive || !Authored || *Authored != Id)
            continue;
        if (Officers.Contains(Unit.id.value))
            ++Strength.Staff;
        else if (Unit.platform != battle::BattlePlatform::None)
            ++Strength.Platforms;
        else if (Unit.troop == battle::UnitTroop::Mounted)
            ++Strength.Mounted;
        else if (Unit.archer)
            ++Strength.Ranged;
        else if (Unit.troop == battle::UnitTroop::Spearman)
            ++Strength.Spears;
        else
            ++Strength.Swords;
    }
    return Strength;
}

TSet<uint64> OfficerUnits(const battle::World& World)
{
    TSet<uint64> Officers;
    for (const auto& Officer : World.officers)
        Officers.Add(Officer.unit.value);
    return Officers;
}

battle::Result<battle::World> BuildWorld(FAutomationTestBase& Test, const FMissionPreset& Preset,
    TMap<uint64, battle::RegimentId>& AuthoredCompanies)
{
    const auto Opening = MakeMissionOpening(Preset);
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart, {}, &AuthoredCompanies), 42);
    if (!Created)
        for (const auto& Diagnostic : Created.diagnostics)
            Test.AddError(Preset.Name + TEXT(" — ") + UTF8_TO_TCHAR(Diagnostic.message.c_str()));
    return Created;
}

void CheckCopperMagic(FAutomationTestBase& Test, const FMissionPreset& Preset, const battle::World& Opening)
{
    using namespace battle;
    auto World = Opening;
    const auto Ring = std::ranges::find_if(World.officers, [&](const auto& Officer)
    {
        return Officer.magic_circle && Officer.magic_school == MagicSchool::Fire;
    });
    if (!Test.TestTrue(Preset.Name + TEXT(" fields a Ring of Power"), Ring != World.officers.end()))
        return;
    const auto& Caster = *FindUnit(World, Ring->unit);
    const auto Leaf = std::ranges::find(World.command_state->hierarchy.nodes, Caster.regiment,
        &command::CommandNode::regiment);
    if (!Test.TestTrue(Preset.Name + TEXT(" gives the ring a tactical command"),
        Caster.regiment && Leaf != World.command_state->hierarchy.nodes.end()))
        return;
    Test.TestTrue(Preset.Name + TEXT(" allows possession from the usual regiment card"),
        RegimentOfficerOrders::ResolvePickerUnit(World, Leaf->id.value) == Caster.id);
    Test.TestTrue(Preset.Name + TEXT(" grants its mage orders over the five-figure ring"),
        CanCommandRegiment(World, Caster.id, Caster.regiment) && MagicCircleRoster(World, Caster.id).size() == 5);

    Command Fire;
    Fire.kind = CommandKind::CastSpell;
    Fire.unit = Caster.id;
    Fire.spell = SpellKind::FireBolt;
    const bool bHasOpeningTarget = std::ranges::any_of(World.regiments, [&](const auto& Regiment)
    {
        if (Regiment.team == UnitTeam(World, Caster))
            return false;
        Fire.regiment = Regiment.id;
        Fire.pose = Regiment.pose;
        return CanTargetSpell(World, Fire);
    });
    Test.TestTrue(Preset.Name + TEXT(" has a valid opening target for the player mage"), bHasOpeningTarget);

    TSet<int32> CastTeams;
    const auto Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
    for (int32 Tick = 0; Tick < 400 && World.outcome == BattleOutcome::Running && CastTeams.Num() < 2; ++Tick)
    {
        if (!Test.TestTrue(Preset.Name + TEXT(" advances while waiting for magic"), bool(Step(World, {}, {}, Navigation))))
            return;
        for (const auto& Event : World.events)
            if (Event.kind == EventKind::SpellResolved && Event.reason != "spell cancelled")
                if (const auto* Mage = FindUnit(World, Event.source))
                    CastTeams.Add(UnitTeam(World, *Mage));
    }
    Test.TestTrue(Preset.Name + TEXT(" has completed allied and hostile spells during normal play"), CastTeams.Num() == 2);
}

bool CrossesAt(const battle::PathResult& Route, battle::Vec3 From, const battle::MarchCrossing& Crossing)
{
    if (Route.status != battle::Status::Ok)
        return false;
    for (const auto& Waypoint : Route.waypoints)
    {
        const auto To = Waypoint.position;
        if ((From.x < 0.f && To.x >= 0.f) || (From.x > 0.f && To.x <= 0.f))
        {
            const float Y = FMath::Lerp(From.y, To.y, -From.x / (To.x - From.x));
            return FMath::Abs(Y - Crossing.y) < Crossing.half_width;
        }
        From = To;
    }
    return false;
}

bool HasCrossingRoute(const battle::World& World, const battle::GridNavigationService& Navigation,
    const battle::ScenarioObjective& Objective, const battle::MarchCrossing& Crossing)
{
    const float Side = FMath::Sign(Objective.center.x);
    const float Yaw = Side > 0.f ? 0.f : battle::Pi;
    for (const auto& Regiment : World.regiments)
    {
        if (Regiment.team == Objective.defending_team || Regiment.pose.position.x * Side >= 0.f ||
            Regiment.units.empty())
            continue;
        const auto* Lead = battle::FindUnit(World, Regiment.units.front());
        if (!Lead || Lead->troop == battle::UnitTroop::Mounted || Lead->platform != battle::BattlePlatform::None)
            continue;
        const auto CanReach = [&](const battle::RegimentState& Moving)
        {
            const battle::Pose Destination{Objective.center, Yaw};
            const auto Route = battle::FindFormationRoute(Navigation, World, Moving, Destination, true);
            return CrossesAt(Route, Moving.pose.position, Crossing);
        };
        if (CanReach(Regiment))
            return true;

        auto Column = battle::TravelColumnFormation(Regiment.formation);
        for (; Column.columns > 0; --Column.columns)
        {
            if (battle::Footprint(Column, uint32(Regiment.units.size())).width_m >= 2.f * Crossing.half_width ||
                !battle::CanReformRegimentHere(World, Regiment, Column))
                continue;
            auto Moving = Regiment;
            Moving.formation = Column;
            if (CanReach(Moving))
                return true;
        }
    }
    return false;
}

void CheckOutpost(FAutomationTestBase& Test, const FMissionPreset& Preset,
    battle::World& World, const battle::GridNavigationService& Navigation)
{
    using namespace battle;
    const auto& Scenario = World.scenario;
    if (!Test.TestTrue(TEXT("Third Outpost loads a fortress and breakthrough objective"),
            Scenario.fortress && Scenario.objective && Preset.Objective.Breakthrough))
        return;
    const auto& Fort = *Scenario.fortress;
    const auto& Objective = *Scenario.objective;
    Test.TestTrue(TEXT("Third Outpost keeps the human garrison and the orc infantry assault"),
        Fort.defending_team == 1 && Objective.defending_team == 1 &&
        Preset.Objective.Breakthrough->Group == 2);
    Test.TestTrue(TEXT("The breakthrough fits inside a traversable part of the courtyard"),
        std::abs(Objective.center.x - Fort.center.x) + Objective.radius_m < Fort.half_width &&
        std::abs(Objective.center.y - Fort.center.y) + Objective.radius_m < Fort.half_height &&
        Navigation.CanTraverse({Objective.center, 0.f}, {Objective.center, 0.f}, {12.f, 12.f}));
    Test.TestTrue(TEXT("The wall posts contain human archers above ground"),
        std::ranges::any_of(World.units, [&](const auto& Unit)
        {
            const auto* Post = FindRegiment(World, Unit.regiment);
            return Unit.archer && Unit.pose.position.z > 0.f && Post && Post->wall_detachment && Post->team == 1;
        }));

    const uint32 Gate = FortressGateSegment(World);
    const auto Assault = std::ranges::find_if(World.regiments, [&](const auto& Regiment)
    {
        const int32 Slot = int32(Regiment.id.value - 1);
        return Slot >= 0 && Slot < MissionRosterCapacity &&
            IsMissionBreakthroughInfantry(Slot, Preset.Roster[Slot], Preset.Objective.Breakthrough->Group);
    });
    if (!Test.TestTrue(TEXT("The garrison has a gate and an opposing breakthrough regiment"),
            Gate > 0 && Gate <= World.siege_segments.size() && Assault != World.regiments.end() &&
            !Assault->units.empty()))
        return;
    auto Approach = *Assault;
    const auto GatePoint = SiegeSegmentAimPoint(World, Gate);
    Approach.pose = {{GatePoint.x - 8.f, GatePoint.y, 0.f}, 0.f};
    const Pose Destination{Objective.center, 0.f};
    Test.TestTrue(TEXT("The intact gate prevents a breakthrough"),
        FindFortressTransitRoute(World, Approach, Destination).status == Status::NoPath);
    Test.TestTrue(TEXT("The gate can be breached"),
        DamageSiegeSegment(World, Gate, Approach.units.front(), World.siege_segments[Gate - 1].remaining_hits));
    Test.TestTrue(TEXT("The enlarged storming infantry can enter through the breach"),
        FindFortressTransitRoute(World, Approach, Destination).status == Status::Ok);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentLargeRingMapStartTest, "RegimentBattle.LargeRingMaps.TacticalStart",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentLargeRingMapStartTest::RunTest(const FString&)
{
    using namespace battle;
    const FString Directory = LargeMapTestDirectory();
    const auto Items = RegimentGameModules::PlayablePresets(MagicalMedievalEraId, Directory);
    for (const auto& Map : LargeRingMaps)
    {
        const FString Label(Map.Label);
        const auto* Item = Algo::FindBy(Items, Map.Id, &FMissionPresetListItem::Id);
        if (!TestNotNull(Label + TEXT(" can be selected in the module"), Item))
            continue;

        FMissionPreset Original;
        const bool bLoadedOriginal = Map.EncounterSeed == INDEX_NONE
            ? RegimentMissionPresets::LoadBuiltIn(Map.Source, Original)
            : RegimentMissionPresets::LoadEncounter(Map.EncounterSeed, Original);
        if (!TestTrue(Label + TEXT(" retains its original source selection"),
                bLoadedOriginal && Original.Terrain == Map.Terrain))
            continue;

        FMissionPreset Preset;
        FText Error;
        if (!RegimentGameModules::LoadPlayable(MagicalMedievalEraId, Directory, *Item, Preset, Error) ||
            !RegimentMissionPresets::Validate(Preset, Error))
        {
            AddError(Label + TEXT(" could not start — ") + Error.ToString());
            continue;
        }

        TestTrue(Label + TEXT(" has a larger field on both axes"),
            Preset.Field.width_m > Original.Field.width_m && Preset.Field.height_m > Original.Field.height_m);
        TestTrue(Label + TEXT(" retains the original factions"),
            Preset.Era.BlueFaction == Original.Era.BlueFaction && Preset.Era.OrangeFaction == Original.Era.OrangeFaction);
        TestTrue(Label + TEXT(" retains the victory conditions"),
            Preset.Objective.Goal == Original.Objective.Goal &&
            Preset.Objective.Crossing == Original.Objective.Crossing &&
            Preset.Objective.RequiredRegiments == Original.Objective.RequiredRegiments &&
            Preset.Objective.CrossingTeam == Original.Objective.CrossingTeam);
        TMap<uint64, RegimentId> BaseCompanies, LargeCompanies;
        auto Base = BuildWorld(*this, Original, BaseCompanies);
        auto Large = BuildWorld(*this, Preset, LargeCompanies);
        if (!TestTrue(Label + TEXT(" creates both tactical worlds"), bool(Base) && bool(Large)))
            continue;
        auto& World = Large.value;
        const TerrainFieldBounds Bounds{Preset.Field.HalfWidth(), Preset.Field.HalfHeight()};
        TestTrue(Label + TEXT(" uses the expanded bounds in tactical play"),
            World.scenario.field_bounds && *World.scenario.field_bounds == Bounds);
        if (Map.Source == MissionCopperRoadBridgeId)
        {
            CheckCopperMagic(*this, Original, Base.value);
            CheckCopperMagic(*this, Preset, World);
        }
        const auto BaseOfficers = OfficerUnits(Base.value);
        const auto LargeOfficers = OfficerUnits(World);
        TestEqual(Label + TEXT(" retains the number of command figures"), LargeOfficers.Num(), BaseOfficers.Num());

        int32 OriginalFoot = 0;
        int32 LargeFoot = 0;
        for (int32 Slot = 0; Slot < MissionRosterCapacity; ++Slot)
        {
            const auto& BeforeEntry = Original.Roster[Slot];
            const auto& AfterEntry = Preset.Roster[Slot];
            const FString Company = FString::Printf(TEXT("%s team %d slot %d"),
                *Label, MissionTeam(Slot), MissionTeamSlot(Slot) + 1);
            TestEqual(Company + TEXT(" retains eligibility"), AfterEntry.bEnabled, BeforeEntry.bEnabled);
            if (!BeforeEntry.bEnabled)
                continue;
            TestTrue(Company + TEXT(" retains troop roles and arrival time"),
                AfterEntry.bCavalry == BeforeEntry.bCavalry && AfterEntry.Platform == BeforeEntry.Platform &&
                AfterEntry.MountedProfile == BeforeEntry.MountedProfile &&
                AfterEntry.InfantryProfile == BeforeEntry.InfantryProfile &&
                AfterEntry.FactionOverride == BeforeEntry.FactionOverride &&
                AfterEntry.ArrivalSeconds == BeforeEntry.ArrivalSeconds &&
                MissionGroup(Slot, AfterEntry) == MissionGroup(Slot, BeforeEntry));
            const RegimentId Id{uint64(Slot + 1)};
            const auto Before = CountRegiment(Base.value, Id, BaseOfficers, BaseCompanies);
            const auto After = CountRegiment(World, Id, LargeOfficers, LargeCompanies);
            if (Map.Source == MissionThirdOutpostId && MissionTeam(Slot) == 0 &&
                AfterEntry.Platform == BattlePlatform::Catapult)
            {
                TestEqual(Company + TEXT(" lists exactly one siege lizard"), AfterEntry.Total(), 1);
                TestEqual(Company + TEXT(" deploys exactly one siege lizard"), After.Platforms, 1);
                TestEqual(Company + TEXT(" deploys without command staff"), After.Staff, 0);
            }
            TestTrue(Company + TEXT(" has its full live starting complement"),
                After.Foot() + After.Mounted + After.Platforms + After.Staff == AfterEntry.Total());
            TestTrue(Company + TEXT(" retains the mounts, platforms and command staff"),
                After.Mounted == Before.Mounted && After.Platforms == Before.Platforms && After.Staff == Before.Staff);
            if (BeforeEntry.InfantryProfile.Contains(TEXT("troll")))
            {
                TestEqual(Company + TEXT(" retains its monster complement"), After.Foot(), Before.Foot());
                continue;
            }
            OriginalFoot += Before.Foot();
            LargeFoot += After.Foot();
            const TPair<int32, int32> Ranks[] = {
                {Before.Swords, After.Swords}, {Before.Spears, After.Spears}, {Before.Ranged, After.Ranged},
            };
            for (const auto& Rank : Ranks)
            {
                TestTrue(Company + TEXT(" has 1.5x–2x live figures in each original foot rank"),
                    2 * Rank.Value >= 3 * Rank.Key && Rank.Value <= 2 * Rank.Key);
            }
        }
        AddInfo(FString::Printf(TEXT("%s: field %d x %d to %d x %d m, line infantry %d to %d"),
            *Label, Original.Field.width_m, Original.Field.height_m, Preset.Field.width_m, Preset.Field.height_m,
            OriginalFoot, LargeFoot));

        std::vector<const RegimentState*> Deployed;
        for (const auto& Regiment : World.regiments)
        {
            // Wall detachments have their own elevated formation and obey siege traversal.
            if (Regiment.wall_detachment || Regiment.units.empty())
                continue;
            const auto Size = Footprint(Regiment);
            const auto ForwardAxis = Forward(Regiment.pose.yaw);
            const auto RightAxis = Right(Regiment.pose.yaw);
            const float ExtentX = .5f * (std::abs(ForwardAxis.x) * Size.depth_m + std::abs(RightAxis.x) * Size.width_m);
            const float ExtentY = .5f * (std::abs(ForwardAxis.y) * Size.depth_m + std::abs(RightAxis.y) * Size.width_m);
            const FString Company = FString::Printf(TEXT("%s regiment %llu"), *Label, Regiment.id.value);
            TestTrue(Company + TEXT(" fits wholly within the battlefield"),
                std::abs(Regiment.pose.position.x) + ExtentX <= Bounds.half_width_m + .01f &&
                std::abs(Regiment.pose.position.y) + ExtentY <= Bounds.half_height_m + .01f);
            TestTrue(Company + TEXT(" starts clear of terrain barriers"),
                FormationTerrainFits(World, Regiment.pose, Size));
            for (const auto* Other : Deployed)
                TestFalse(Company + FString::Printf(TEXT(" does not overlap regiment %llu"), Other->id.value),
                    RectanglesOverlap(Regiment.pose, Size, Other->pose, Footprint(*Other)));
            Deployed.push_back(&Regiment);
        }
        const auto Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
        if (Map.Goal == EMissionGoal::Crossing)
        {
            const auto Crossings = MarchCrossingsFor(Preset.Terrain);
            if (TestTrue(Label + TEXT(" has its river objective and chosen crossing"),
                    World.scenario.objective && Preset.Objective.Crossing >= 0 &&
                    size_t(Preset.Objective.Crossing) < Crossings.size()))
            {
                const auto& Objective = *World.scenario.objective;
                const auto& Crossing = Crossings[Preset.Objective.Crossing];
                TestTrue(Label + TEXT(" marks the correct bank and crossing"),
                    Objective.defending_team == 1 - Preset.Objective.CrossingTeam &&
                    FMath::IsNearlyEqual(Objective.center.y, Crossing.y) &&
                    (Preset.Objective.CrossingTeam == 0 ? Objective.center.x > MarchRiverHalfWidth
                                                       : Objective.center.x < -MarchRiverHalfWidth) &&
                    Crossing.ford == (Map.Source == MissionSoLeylId));
                TestTrue(Label + TEXT(" attacking infantry can reach the far bank via the designated crossing"),
                    HasCrossingRoute(World, Navigation, Objective, Crossing));
            }
        }
        else if (Map.Goal == EMissionGoal::Eliminate)
        {
            TestFalse(Label + TEXT(" is still an elimination encounter without an objective marker"),
                World.scenario.objective.has_value());
            if (Map.Terrain == MarchTerrain::Hill)
                TestTrue(Label + TEXT(" has a traversable hill and crest"),
                    World.scenario.hill && HillObjectiveCrest(*World.scenario.hill));
            if (Map.Terrain == MarchTerrain::StoneWalls)
                TestTrue(Label + TEXT(" has stone walls that block tactical movement"),
                    std::ranges::any_of(World.scenario.obstacles, [](const auto& Area)
                    {
                        return Area.feature == TerrainFeature::StoneWall && TerrainBlocksMovement(Area);
                    }));
        }

        if (Map.Goal == EMissionGoal::Breakthrough)
        {
            auto BreachWorld = World;
            CheckOutpost(*this, Preset, BreachWorld, Navigation);
        }

        FRegimentMissionProgress Progress(Preset, World);
        for (int32 Tick = 0; Tick < 10; ++Tick)
        {
            if (!TestTrue(Label + TEXT(" advances through the initial simulation ticks"),
                    bool(Step(World, {}, {}, Navigation))))
                break;
            Progress.Update(World);
        }
        TestTrue(Label + TEXT(" remains playable after ten ticks"),
            World.tick == 10 && World.outcome == BattleOutcome::Running && World.command_state.has_value());
    }
    return !HasAnyErrors();
}
#endif
