#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentMissionPreset.h"
#include "RegimentMissionAuthoring.h"
#include "RegimentMissionScenario.h"
#include "RegimentOfficerOrders.h"
#include "RegimentEraCatalog.h"
#include "RegimentFigureEquipment.h"
#include "RegimentGameModules.h"
#include "battle/Formation.h"
#include "battle/Navigation.h"
#include "battle/Officers.h"
#include "battle/Simulation.h"

#include "Containers/Set.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#include <limits>
#include <tuple>

namespace
{
struct FMissionPresetTestFolder
{
    const FString TestRoot = FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir()) / TEXT("MissionPresetTests");
    const FString Path = TestRoot / FGuid::NewGuid().ToString(EGuidFormats::Digits);

    ~FMissionPresetTestFolder()
    {
        if (Path != TestRoot && FPaths::IsUnderDirectory(Path, TestRoot))
            IFileManager::Get().DeleteDirectory(*Path, false, true);
    }

    bool WriteFixture(FGuid Id, const TCHAR* Contents) const
    {
        const FString Filename = Path / (Id.ToString(EGuidFormats::Digits) + TEXT(".json"));
        return IFileManager::Get().MakeDirectory(*Path, true) &&
            FFileHelper::SaveStringToFile(Contents, *Filename);
    }
};

FString PresetFixture(int32 Version, const TCHAR* AdditionalEntryFields, const TCHAR* AdditionalPresetFields)
{
    TArray<FString> Entries;
    for (int32 Index = 0; Index < MissionRegimentCount; ++Index)
    {
        Entries.Add(FString::Printf(TEXT("{\"type\":\"Infantry\",\"swords\":28,\"archers\":8,\"spearmen\":7,\"mounted\":40%s}"),
            AdditionalEntryFields));
    }
    return FString::Printf(TEXT("{\"schema_version\":%d,\"name\":\"Fixture\",\"terrain\":\"River\",\"regiments\":[%s]%s}"),
        Version, *FString::Join(Entries, TEXT(",")), AdditionalPresetFields);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentOrcCommanderPresetTest, "RegimentBattle.MissionPresets.OrcCommander",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentOrcCommanderPresetTest::RunTest(const FString&)
{
    FMissionPreset Draft;
    if (!TestTrue(TEXT("The orc army is available"), RegimentMissionPresets::LoadBuiltIn(MissionElvenTimeScoutId, Draft)))
        return false;

    const FMissionPresetTestFolder Folder;
    FText Error;
    for (bool bMounted : {false, true})
    {
        Draft.Name = bMounted ? TEXT("Mounted Orc QA") : TEXT("Foot Orc QA");
        Draft.Era.SetMountedOrcCommander(1, bMounted);
        FGuid Id;
        FMissionPreset Loaded;
        if (!RegimentMissionPresets::SaveCopy(Folder.Path, Draft, Id, Error) ||
            !RegimentMissionPresets::Load(Folder.Path, Id, Loaded, Error))
        {
            AddError(FString::Printf(TEXT("The commander choice must survive saving and loading the mission: %s"),
                *Error.ToString()));
            return false;
        }
        const auto Scenario = BuildPresetBattle(Loaded, MakeMissionOpening(Loaded), EMissionDeployment::AuthoredStart);
        if (!TestTrue(TEXT("The orc side remains part of the command hierarchy"), Scenario.command_setup.has_value()))
            return false;
        const auto& Nodes = Scenario.command_setup->hierarchy.nodes;
        const auto Army = std::ranges::find_if(Nodes, [](const auto& Node)
            { return Node.level == battle::command::Level::Army && Node.team == 1; });
        if (!TestTrue(TEXT("The orc army retains a general"), Army != Nodes.end()))
            return false;
        const auto Officer = std::ranges::find(Scenario.officers, Army->commander, &battle::OfficerSpec::id);
        if (!TestTrue(TEXT("The army commander is an officer in the actual battle"), Officer != Scenario.officers.end()))
            return false;
        const auto General = std::ranges::find(Scenario.units, Officer->unit, &battle::UnitSpec::id);
        if (!TestTrue(TEXT("The chosen general's tactical figure is deployed"), General != Scenario.units.end()))
            return false;
        if (bMounted)
            TestTrue(TEXT("Choosing the mounted general deploys a rider"), General->troop == battle::UnitTroop::Mounted);
        else
            TestTrue(TEXT("Choosing the warchief deploys the durable foot hero as general"),
                General->troop == battle::UnitTroop::Infantry && General->health >= 30.f && General->weapon.damage >= 5.f);
    }
    return !HasAnyErrors();
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentArmyCommanderPresetTest, "RegimentBattle.MissionPresets.ArmyCommander",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentArmyCommanderPresetTest::RunTest(const FString&)
{
    const auto* Era = RegimentEraCatalog::Find(MagicalMedievalEraId);
    if (!TestNotNull(TEXT("The magical medieval era is available"), Era))
        return false;

    FMissionPreset Draft;
    RegimentMissionPresets::ApplyEra(Draft, *Era);
    Draft.Name = TEXT("Army commander styles");
    Draft.bDirectDeployment = true;
    Draft.Terrain = battle::MarchTerrain::OpenField;
    Draft.Era.ArmyCommanderStyles[0] = EMissionCommanderStyle::Rapid;
    Draft.Era.ArmyCommanderStyles[1] = EMissionCommanderStyle::Watchful;

    const FMissionPresetTestFolder Folder;
    FGuid Id;
    FText Error;
    FMissionPreset Loaded;
    if (!TestTrue(TEXT("Both staff choices survive saving and loading"),
        RegimentMissionPresets::SaveCopy(Folder.Path, Draft, Id, Error) &&
        RegimentMissionPresets::Load(Folder.Path, Id, Loaded, Error)))
        return false;
    TestTrue(TEXT("Each side keeps its own choice"),
        Loaded.Era.ArmyCommanderStyles[0] == EMissionCommanderStyle::Rapid &&
        Loaded.Era.ArmyCommanderStyles[1] == EMissionCommanderStyle::Watchful);

    const auto Scenario = BuildPresetBattle(Loaded, MakeMissionOpening(Loaded), EMissionDeployment::AuthoredStart);
    if (!TestTrue(TEXT("The battle uses a command hierarchy"), Scenario.command_setup.has_value()))
        return false;
    const auto& Hierarchy = Scenario.command_setup->hierarchy;
    const auto ArmyProfile = [&](int32 Team) -> const battle::command::OfficerProfile*
    {
        const auto Army = std::ranges::find_if(Hierarchy.nodes, [Team](const auto& Node)
            { return Node.level == battle::command::Level::Army && Node.team == Team; });
        if (Army == Hierarchy.nodes.end())
            return nullptr;
        const auto Profile = std::ranges::find(Hierarchy.officers, Army->commander,
            &battle::command::OfficerProfile::officer);
        return Profile == Hierarchy.officers.end() ? nullptr : &*Profile;
    };
    const auto* Rapid = ArmyProfile(0);
    const auto* Watchful = ArmyProfile(1);
    if (!TestNotNull(TEXT("Blue has a chief"), Rapid) || !TestNotNull(TEXT("Orange has a chief"), Watchful))
        return false;

    TestTrue(TEXT("The rapid chief reconsiders orders more often"), Rapid->reevaluation_ticks < Watchful->reevaluation_ticks);
    TestTrue(TEXT("The watchful chief sees farther"),
        Rapid->command_radius_m.value_or(0.f) < Watchful->command_radius_m.value_or(0.f));
    TestTrue(TEXT("The watchful chief inspires more confidence"), Rapid->charisma < Watchful->charisma);

    const auto BeforeSave = BuildPresetBattle(Draft, MakeMissionOpening(Draft), EMissionDeployment::AuthoredStart);
    for (const auto* Profile : {Rapid, Watchful})
    {
        const auto Officer = std::ranges::find(Scenario.officers, Profile->officer, &battle::OfficerSpec::id);
        if (!TestTrue(TEXT("The chosen chief has a battle officer"), Officer != Scenario.officers.end()))
            return false;
        const auto Figure = std::ranges::find(Scenario.units, Officer->unit, &battle::UnitSpec::id);
        const auto Authored = std::ranges::find(BeforeSave.units, Officer->unit, &battle::UnitSpec::id);
        if (!TestTrue(TEXT("The chosen chief's name survives saving and loading"),
            Figure != Scenario.units.end() && Authored != BeforeSave.units.end() &&
            !Figure->name.empty() && Figure->name == Authored->name))
            return false;
    }

    Draft.Era.ArmyCommanderStyles[0] = static_cast<EMissionCommanderStyle>(255);
    TestFalse(TEXT("Unknown commander styles are rejected"), RegimentMissionPresets::Validate(Draft, Error));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionIndividualsTest, "RegimentBattle.MissionPresets.Individuals",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionIndividualsTest::RunTest(const FString& Parameters)
{
    const auto* Era = RegimentEraCatalog::Find(MagicalMedievalEraId);
    if (!TestNotNull(TEXT("Magical medieval era is present"), Era))
        return false;
    FMissionPreset Draft;
    RegimentMissionPresets::ApplyEra(Draft, *Era);
    Draft.Name = TEXT("Индивидуальный состав");
    Draft.Era.BlueFaction = TEXT("humans");
    Draft.Era.OrangeFaction = TEXT("orcs");
    Draft.bDirectDeployment = true;
    Draft.Terrain = battle::MarchTerrain::OpenField;
    Draft.Individuals[0][0] = {EMissionIndividualKind::Hero};
    Draft.Individuals[0][1] = {EMissionIndividualKind::Thunder, true, -22.f, -8.f};
    Draft.Individuals[0][2] = {EMissionIndividualKind::Absolute};
    Draft.Individuals[0][3] = {EMissionIndividualKind::Fire, true};
    Draft.Individuals[1][0] = {EMissionIndividualKind::Troll};
    Draft.Individuals[1][1] = {EMissionIndividualKind::Wolf};

    FText Error;
    auto Invalid = Draft;
    Invalid.Individuals[1][1].Kind = EMissionIndividualKind::Thunder;
    TestFalse(TEXT("Royal specialists cannot be recruited by the Orcs"), RegimentMissionPresets::Validate(Invalid, Error));
    Invalid = Draft;
    Invalid.Individuals[0][0].bMedallion = true;
    TestFalse(TEXT("A non-caster cannot buy the medallion"), RegimentMissionPresets::Validate(Invalid, Error));
    TestEqual(TEXT("Each selected medallion adds exactly ten coins"), MissionIndividualEquipmentCost(Draft, 0), 20);
    TestEqual(TEXT("Other team has its own equipment subtotal"), MissionIndividualEquipmentCost(Draft, 1), 0);

    const FMissionPresetTestFolder Folder;
    FGuid Id;
    if (!TestTrue(TEXT("Individual roster saves"), RegimentMissionPresets::SaveCopy(Folder.Path, Draft, Id, Error)))
        return false;
    FMissionPreset Loaded;
    if (!TestTrue(TEXT("Individual roster loads"), RegimentMissionPresets::Load(Folder.Path, Id, Loaded, Error)))
        return false;
    TestTrue(TEXT("Type, item and coordinates round-trip"),
        Loaded.Individuals[0][1] == Draft.Individuals[0][1] && Loaded.Individuals[1][0] == Draft.Individuals[1][0]);

    const auto Opening = MakeMissionOpening(Loaded);
    const auto Scenario = BuildPresetBattle(Loaded, Opening, EMissionDeployment::AuthoredStart);
    auto Created = battle::CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("Individual units form a valid tactical world"), bool(Created)))
        return false;
    const auto& World = Created.value;
    const auto FindOfficer = [&](int32 Team, int32 Slot)
    {
        return std::ranges::find(World.officers, MissionIndividualId(Team, Slot), &battle::OfficerSpec::unit);
    };
    const auto Thunder = FindOfficer(0, 1);
    if (!TestTrue(TEXT("A selected Thunder mage actually spawns"), Thunder != World.officers.end()))
        return false;
    TestTrue(TEXT("The chosen caster carries its medallion and school"),
        Thunder->magic_school == battle::MagicSchool::Thunder && Thunder->simplification_medallion && !Thunder->magic_circle);
    const auto* Mage = battle::FindUnit(World, Thunder->unit);
    TestTrue(TEXT("The mage honors a free authored start"), Mage && Mage->pose.position.x == -22.f && Mage->pose.position.y == -8.f);
    const auto TrollId = MissionIndividualId(1, 0);
    const auto* Troll = battle::FindUnit(World, TrollId);
    if (!TestNotNull(TEXT("The selected troll spawns with its individual roster ID"), Troll))
        return false;
    TestTrue(TEXT("The individual troll is alive and belongs to the enemy"),
        Troll->alive && Troll->monster_kind == battle::MonsterKind::Troll && battle::UnitTeam(World, *Troll) == 1);
    TestEqual(TEXT("Exactly one living troll is spawned"), std::ranges::count_if(World.units,
        [](const auto& Unit) { return Unit.alive && Unit.monster_kind == battle::MonsterKind::Troll; }), std::ptrdiff_t{1});
    const auto* Carrier = battle::FindRegiment(World, Troll->regiment);
    TestTrue(TEXT("The troll is the only member of an autonomous regiment"),
        Carrier && Carrier->autonomous_single_figure && Carrier->units.size() == 1 && Carrier->units.front() == TrollId);
    TestTrue(TEXT("The troll has no officer and no regiment commander"),
        FindOfficer(1, 0) == World.officers.end() && !battle::Commander(World, Troll->regiment));
    const auto Hero = MissionIndividualId(0, 0);
    TestTrue(TEXT("The standalone hero can be picked for possession"),
        RegimentOfficerOrders::ResolvePickerUnit(World, RegimentOfficerOrders::MagicPickerNode(Hero)) == Hero);
    const auto Preview = BuildMissionAuthoringPreview(Loaded, Error);
    TestTrue(TEXT("The deployment preview includes the selected characters"),
        Preview && Preview->Spawns.ContainsByPredicate([&](const FMissionAuthoringSpawn& Spawn)
        { return Spawn.Slot == INDEX_NONE && Spawn.Team == 1 && Spawn.IndividualSlot == 0; }));

    auto WithoutIndividuals = Draft;
    WithoutIndividuals.Individuals = {};
    WithoutIndividuals.Name = TEXT("Старый состав");
    FGuid LegacyId;
    FMissionPreset Legacy;
    TestTrue(TEXT("A save without the new roster still loads as an empty individual roster"),
        RegimentMissionPresets::SaveCopy(Folder.Path, WithoutIndividuals, LegacyId, Error) &&
        RegimentMissionPresets::Load(Folder.Path, LegacyId, Legacy, Error) &&
        Legacy.Individuals[0][0].Kind == EMissionIndividualKind::None);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionPresetVersionTwoTest, "RegimentBattle.MissionPresets.VersionTwo",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionPresetVersionTwoTest::RunTest(const FString& Parameters)
{
    const FMissionPresetTestFolder Folder;
    const FGuid Id = FGuid::NewGuid();
    const FString Fixture = PresetFixture(2,
        TEXT(",\"enabled\":true,\"group\":2,\"start_x\":-14.5,\"start_y\":-20"),
        TEXT(",\"objective\":{\"goal\":\"Crossing\",\"time_limit_seconds\":120,\"crossing\":1,\"required_regiments\":2,\"crossing_team\":0},\"briefing\":\"Цель\",\"sources\":[\"https://example.org/history\"]"));
    if (!TestTrue(TEXT("Writes a complete version 2 fixture"), Folder.WriteFixture(Id, *Fixture)))
        return false;

    FMissionPreset Loaded;
    FText Error;
    if (!TestTrue(TEXT("Loads a scenario saved with the version 2 schema"), RegimentMissionPresets::Load(Folder.Path, Id, Loaded, Error)))
        return false;
    TestEqual(TEXT("Reads the existing troop fields"), Loaded.Roster[0].Swords, 28);
    TestEqual(TEXT("Reads an explicit group"), Loaded.Roster[0].Group, 2);
    TestEqual(TEXT("Reads an explicit start X"), Loaded.Roster[0].StartX.value_or(0.f), -14.5f);
    TestEqual(TEXT("Reads an explicit start Y"), Loaded.Roster[0].StartY.value_or(0.f), -20.f);
    TestEqual(TEXT("Reads goal type"), Loaded.Objective.Goal, EMissionGoal::Crossing);
    TestEqual(TEXT("Reads time limit"), Loaded.Objective.TimeLimitSeconds, 120);
    TestEqual(TEXT("Reads required regiments"), Loaded.Objective.RequiredRegiments, 2);
    TestEqual(TEXT("Uses the file identity for a later in-place save"), Loaded.EditableCopyId, Id);
    TestEqual(TEXT("Reads the authored briefing"), Loaded.Briefing, FString(TEXT("Цель")));
    TestFalse(TEXT("Version 2 copies keep the legacy era"), Loaded.Era.IsSet());
    TestEqual(TEXT("A version 2 copy without field data keeps its width"), Loaded.Field.width_m, 120);
    TestEqual(TEXT("A version 2 copy without field data keeps its depth"), Loaded.Field.height_m, 76);
    if (TestEqual(TEXT("Reads one source"), Loaded.Sources.Num(), 1))
        TestEqual(TEXT("Preserves the source URL"), Loaded.Sources[0], FString(TEXT("https://example.org/history")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionPresetLegacyTest, "RegimentBattle.MissionPresets.ReadsLegacyCopy",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionPresetLegacyTest::RunTest(const FString& Parameters)
{
    const FMissionPresetTestFolder Folder;
    const FGuid Id = FGuid::NewGuid();
    const FString Fixture = PresetFixture(1, TEXT(""), TEXT(""));
    if (!TestTrue(TEXT("Writes a legacy preset"), Folder.WriteFixture(Id, *Fixture)))
        return false;

    FMissionPreset Loaded;
    FText Error;
    if (!TestTrue(TEXT("Opens the old copy"), RegimentMissionPresets::Load(Folder.Path, Id, Loaded, Error)))
        return false;
    for (int32 Slot = 0; Slot < MissionRosterCapacity; ++Slot)
    {
        const auto& Entry = Loaded.Roster[Slot];
        TestEqual(TEXT("Legacy missions only activate their original slots"), Entry.bEnabled, Slot < MissionRegimentCount);
        TestFalse(TEXT("Legacy X remains automatic"), Entry.StartX.has_value());
        TestFalse(TEXT("Legacy Y remains automatic"), Entry.StartY.has_value());
    }
    TestEqual(TEXT("The last blue regiment retains its group"), MissionGroup(5, Loaded.Roster[5]), 3);
    TestEqual(TEXT("The first orange regiment retains its group"), MissionGroup(6, Loaded.Roster[6]), 1);
    TestEqual(TEXT("Preserves the existing victory behavior"), Loaded.Objective.Goal, EMissionGoal::Eliminate);
    TestFalse(TEXT("Old copies keep the legacy era"), Loaded.Era.IsSet());
    TestEqual(TEXT("A version 1 copy keeps its width"), Loaded.Field.width_m, 120);
    TestEqual(TEXT("A version 1 copy keeps its depth"), Loaded.Field.height_m, 76);
    TestTrue(TEXT("Old presets play under current regiment rules"), Loaded.bRegimentTactics);
    TestFalse(TEXT("Old presets do not allow shooting into a melee"), Loaded.bRiskyVolley);
    TestFalse(TEXT("Old presets retain the march opening"), Loaded.bDirectDeployment);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionPaintedTerrainTest, "RegimentBattle.MissionPresets.PaintedTerrain",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionPaintedTerrainTest::RunTest(const FString& Parameters)
{
    const FMissionPresetTestFolder Folder;
    const FGuid Id = FGuid::NewGuid();
    const FString Fixture = PresetFixture(1, TEXT(""),
        TEXT(",\"painted_terrain\":[{\"feature\":\"Forest\",\"min_x\":-30,\"min_y\":-8,\"max_x\":-14,\"max_y\":6},"
             "{\"feature\":\"PloughedField\",\"min_x\":-32,\"min_y\":8,\"max_x\":-12,\"max_y\":20}]"));
    if (!TestTrue(TEXT("Writes an authored terrain fixture"), Folder.WriteFixture(Id, *Fixture)))
        return false;

    FMissionPreset Loaded;
    FText Error;
    if (!TestTrue(TEXT("Loads a preset with painted terrain"), RegimentMissionPresets::Load(Folder.Path, Id, Loaded, Error)))
        return false;
    TestTrue(TEXT("Painted terrain takes the mission directly into battle"), Loaded.StartsInBattle());
    Loaded.Name = TEXT("Painted forest copy");
    FGuid CopyId;
    if (!TestTrue(TEXT("The painted map saves"), RegimentMissionPresets::SaveCopy(Folder.Path, Loaded, CopyId, Error)) ||
        !TestTrue(TEXT("The painted map reloads"), RegimentMissionPresets::Load(Folder.Path, CopyId, Loaded, Error)))
        return false;

    const auto Opening = MakeMissionOpening(Loaded);
    auto Created = battle::CreateWorld(BuildPresetBattle(Loaded, Opening, EMissionDeployment::AuthoredStart), 42);
    if (!TestTrue(TEXT("Painted terrain enters a valid tactical world"), bool(Created)))
        return false;
    const battle::Obstacle Forest{-30.f, -8.f, -14.f, 6.f, false, battle::TerrainFeature::Forest};
    const auto& Areas = Created.value.scenario.obstacles;
    TestTrue(TEXT("The tactical world receives the authored forest"), std::ranges::find(Areas, Forest) != Areas.end());
    TestTrue(TEXT("The ploughed field prevents a wheeled charge"),
        battle::TerrainForbidsCharge({-30.f, 14.f, 0.f}, {-14.f, 14.f, 0.f}, Areas, true));
    const auto Preview = BuildMissionAuthoringPreview(Loaded, Error);
    TestTrue(TEXT("The deployment preview displays the authored forest"), Preview && Preview->Terrain.Contains(Forest));

    const FString Legacy = PresetFixture(1, TEXT(""), TEXT(""));
    if (!TestTrue(TEXT("Writes a legacy preset"), Folder.WriteFixture(Id, *Legacy)))
        return false;
    TestTrue(TEXT("Loading an old map clears painted areas and restores the march"),
        RegimentMissionPresets::Load(Folder.Path, Id, Loaded, Error) &&
        Loaded.PaintedTerrain.IsEmpty() && !Loaded.StartsInBattle());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionPaintedTerrainValidationTest, "RegimentBattle.MissionPresets.PaintedTerrainValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionPaintedTerrainValidationTest::RunTest(const FString& Parameters)
{
    using F = battle::TerrainFeature;
    const battle::Obstacle Road{-56.f, 28.f, -54.f, 30.f, false, F::Road};
    FMissionPreset Draft;
    Draft.PaintedTerrain.Init(Road, 64);
    FText Error;
    TestTrue(TEXT("64 two-metre patches fit in the default field"), RegimentMissionPresets::Validate(Draft, Error));
    Draft.PaintedTerrain.Add(Road);
    TestFalse(TEXT("Rejects a 65th painted zone"), RegimentMissionPresets::Validate(Draft, Error));

    Draft.PaintedTerrain.SetNum(1);
    Draft.PaintedTerrain[0].max_x = -55.f;
    TestFalse(TEXT("Rejects a painted zone shorter than two metres"), RegimentMissionPresets::Validate(Draft, Error));
    Draft.PaintedTerrain[0] = {-62.f, 28.f, -58.f, 30.f, false, F::Road};
    TestFalse(TEXT("Rejects a painted zone crossing the board edge"), RegimentMissionPresets::Validate(Draft, Error));
    Draft.PaintedTerrain[0] = Road;
    Draft.PaintedTerrain[0].feature = F::StoneWall;
    TestFalse(TEXT("Rejects a terrain feature outside the palette"), RegimentMissionPresets::Validate(Draft, Error));
    Draft.PaintedTerrain[0] = Road;
    Draft.PaintedTerrain[0].max_x = std::numeric_limits<float>::infinity();
    TestFalse(TEXT("Rejects a non-finite world coordinate"), RegimentMissionPresets::Validate(Draft, Error));
    Draft.PaintedTerrain[0] = Road;
    Draft.bReadOnlyPreset = true;
    TestFalse(TEXT("Rejects paint on a read-only mission"), RegimentMissionPresets::Validate(Draft, Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionPresetRoundTripTest, "RegimentBattle.MissionPresets.RoundTrip",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionPresetRoundTripTest::RunTest(const FString& Parameters)
{
    const FMissionPresetTestFolder Folder;
    FMissionPreset Original;
    Original.Name = TEXT("  У стен  ");
    Original.Terrain = battle::MarchTerrain::StirlingBridge;
    Original.Objective = {EMissionGoal::Crossing, 150, 1, 3, 1};
    Original.bRiskyVolley = true;
    Original.bDirectDeployment = true;
    Original.Briefing = TEXT("Перейти на другой берег.");
    Original.Sources.Add(TEXT("https://example.org/bridge"));
    for (int32 Index = 0; Index < MissionRegimentCount; ++Index)
    {
        auto& Entry = Original.Roster[Index];
        Entry.Swords = 27 + Index;
        Entry.Archers = 19 - Index;
        Entry.Spearmen = Index;
        Entry.Mounted = 97 - Index;
        Entry.bCavalry = Index % 2 == 0;
    }
    Original.Roster[0].StartX = -43.5f;
    Original.Roster[7].bEnabled = false;
    Original.Roster[7].Group = 3;

    FText Error;
    FGuid Id;
    if (!TestTrue(TEXT("Saves a named copy"), RegimentMissionPresets::SaveCopy(Folder.Path, Original, Id, Error)))
        return false;
    TestTrue(TEXT("Assigns a valid identity"), Id.IsValid());
    FString Contents;
    const FString Filename = Folder.Path / (Id.ToString(EGuidFormats::Digits) + TEXT(".json"));
    if (TestTrue(TEXT("Reads back the saved JSON"), FFileHelper::LoadFileToString(Contents, *Filename)))
    {
        TSharedPtr<FJsonObject> Json;
        if (TestTrue(TEXT("Parses the saved JSON"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Contents), Json)))
        {
            TestEqual(TEXT("Still writes schema 2 for legacy missions"), Json->GetIntegerField(TEXT("schema_version")), 2);
            TestFalse(TEXT("Writes a legacy copy without era metadata"), Json->HasField(TEXT("era")));
            TestFalse(TEXT("Omits default field dimensions from the JSON"), Json->HasField(TEXT("field")));
        }
    }

    const auto Choices = RegimentMissionPresets::List(Folder.Path);
    if (!TestEqual(TEXT("One copy appears in the list"), Choices.Num(), 1))
        return false;
    TestEqual(TEXT("List returns the copy identity"), Choices[0].Id, Id);
    TestEqual(TEXT("List shows the trimmed Cyrillic name"), Choices[0].Name, FString(TEXT("У стен")));

    FMissionPreset Loaded;
    if (!TestTrue(TEXT("Loads the copy by identity"), RegimentMissionPresets::Load(Folder.Path, Id, Loaded, Error)))
        return false;
    TestEqual(TEXT("Preserves the selected terrain"), Loaded.Terrain, battle::MarchTerrain::StirlingBridge);
    TestEqual(TEXT("Preserves crossing time"), Loaded.Objective.TimeLimitSeconds, 150);
    TestEqual(TEXT("Preserves required regiments"), Loaded.Objective.RequiredRegiments, 3);
    TestEqual(TEXT("Preserves the attacking side"), Loaded.Objective.CrossingTeam, 1);
    TestTrue(TEXT("Preserves permissive ranged fire"), Loaded.bRiskyVolley);
    TestTrue(TEXT("Preserves authored deployment"), Loaded.bDirectDeployment);
    TestEqual(TEXT("Preserves a custom X"), Loaded.Roster[0].StartX.value_or(0.f), -43.5f);
    TestFalse(TEXT("Leaves untouched Y automatic"), Loaded.Roster[0].StartY.has_value());
    TestFalse(TEXT("Preserves a disabled slot"), Loaded.Roster[7].bEnabled);
    TestEqual(TEXT("Preserves the group of a disabled slot"), Loaded.Roster[7].Group, 3);
    TestEqual(TEXT("Preserves the briefing"), Loaded.Briefing, Original.Briefing);
    if (TestEqual(TEXT("Preserves one source"), Loaded.Sources.Num(), 1))
        TestEqual(TEXT("Preserves the source"), Loaded.Sources[0], Original.Sources[0]);
    for (int32 Index = 0; Index < MissionRegimentCount; ++Index)
    {
        const auto& Entry = Loaded.Roster[Index];
        const auto Label = [Index](const TCHAR* Field) { return FString::Printf(TEXT("Slot %d preserves %s"), Index, Field); };
        TestEqual(Label(TEXT("swords")), Entry.Swords, 27 + Index);
        TestEqual(Label(TEXT("archers")), Entry.Archers, 19 - Index);
        TestEqual(Label(TEXT("spearmen")), Entry.Spearmen, Index);
        TestEqual(Label(TEXT("mounted")), Entry.Mounted, 97 - Index);
        TestEqual(Label(TEXT("its type")), Entry.bCavalry, Index % 2 == 0);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionPresetValidateTest, "RegimentBattle.MissionPresets.ValidatesConfiguration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionPresetValidateTest::RunTest(const FString& Parameters)
{
    FMissionPreset Preset;
    FText Error;
    const auto Reject = [this, &Preset, &Error](const TCHAR* Label)
    {
        TestFalse(Label, RegimentMissionPresets::Validate(Preset, Error));
        TestFalse(TEXT("Explains why the mission cannot start"), Error.IsEmpty());
    };

    Preset.bRegimentTactics = false;
    Preset.bRiskyVolley = true;
    Reject(TEXT("Risky volley requires the new tactical rules"));
    Preset.bRegimentTactics = true;
    Preset.bRiskyVolley = false;

    Preset.Roster[0].StartX = 57.f;
    Reject(TEXT("Rejects a start off the playable field"));
    Preset.Roster[0].StartX = 0.f;
    Preset.Roster[0].StartY = -12.f;
    Reject(TEXT("Rejects a start in the river"));
    Preset.Roster[0].StartX = -1.f;
    Preset.Roster[0].StartY = 3.5f;
    Reject(TEXT("Rejects a position at the ford edge too narrow for the marching column"));
    Preset.Roster[0].StartY = 0.f;
    TestTrue(TEXT("Allows a column centered on the ford"), RegimentMissionPresets::Validate(Preset, Error));
    Preset.Roster[0].StartX.reset();
    Preset.Roster[0].StartY.reset();
    Preset.Roster[0].Group = 4;
    Reject(TEXT("Rejects a group outside the command structure"));
    Preset.Roster[0].Group = 0;

    for (int32 Index = 0; Index < MissionRegimentsPerTeam; ++Index)
        Preset.Roster[Index].bEnabled = false;
    Reject(TEXT("Rejects an army with no active regiments"));

    Preset.Roster[0].bEnabled = true;
    Preset.Objective.Goal = EMissionGoal::Crossing;
    Preset.Terrain = battle::MarchTerrain::OpenField;
    Reject(TEXT("A crossing mission requires a river terrain"));
    Preset.Terrain = battle::MarchTerrain::River;
    Preset.Objective.RequiredRegiments = 2;
    Reject(TEXT("Rejects a target greater than the active regiment count"));
    Preset.Objective.RequiredRegiments = 1;
    Preset.Roster[0].StartX = 18.f;
    Reject(TEXT("Rejects active attackers already on the destination bank"));
    Preset.Roster[0].StartX.reset();
    TestTrue(TEXT("One attacker on the origin bank satisfies the configuration"), RegimentMissionPresets::Validate(Preset, Error));

    Preset.Terrain = battle::MarchTerrain::Kalka;
    Preset.Objective.Crossing = 0;
    Reject(TEXT("Rejects a side ford outside the resized battlefield"));
    TestTrue(TEXT("Names the invalid ford field"), Error.ToString().Contains(TEXT("objective.crossing")));
    Preset.Objective.Crossing = 1;
    TestTrue(TEXT("Keeps the center ford usable on the resized battlefield"), RegimentMissionPresets::Validate(Preset, Error));
    Preset.Terrain = battle::MarchTerrain::River;
    Preset.Objective.Goal = EMissionGoal::ReserveExercise;
    Preset.Roster[2].bEnabled = true;
    Reject(TEXT("Exercise needs two enabled blue regiments in the same group"));
    Preset.Roster[2].Group = 1;
    TestTrue(TEXT("Two blue regiments in the same group can start the exercise"), RegimentMissionPresets::Validate(Preset, Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionPresetCopiesTest, "RegimentBattle.MissionPresets.SaveCopies",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionPresetCopiesTest::RunTest(const FString& Parameters)
{
    const FMissionPresetTestFolder Folder;
    FMissionPreset First;
    First.Name = TEXT("Миссия");
    First.Terrain = battle::MarchTerrain::OpenField;
    FText Error;
    FGuid FirstId;
    if (!TestTrue(TEXT("Saves the first copy"), RegimentMissionPresets::SaveCopy(Folder.Path, First, FirstId, Error)))
        return false;

    FMissionPreset Second = First;
    Second.Name = TEXT(" МИССИЯ ");
    Second.Terrain = battle::MarchTerrain::StoneWalls;
    FGuid SecondId;
    TestFalse(TEXT("Rejects a case-insensitive Cyrillic name collision"),
        RegimentMissionPresets::SaveCopy(Folder.Path, Second, SecondId, Error));
    TestFalse(TEXT("Explains the collision"), Error.IsEmpty());

    Second.Name = TEXT("Second");
    TestTrue(TEXT("Saves the edited setup under a new name"),
        RegimentMissionPresets::SaveCopy(Folder.Path, Second, SecondId, Error));
    TestTrue(TEXT("The two saves have distinct identities"), SecondId.IsValid() && SecondId != FirstId);
    TestEqual(TEXT("Both saved copies remain in the list"), RegimentMissionPresets::List(Folder.Path).Num(), 2);
    FMissionPreset Loaded;
    TestTrue(TEXT("First copy can still be loaded"), RegimentMissionPresets::Load(Folder.Path, FirstId, Loaded, Error));
    TestEqual(TEXT("Saving an edited setup keeps the first terrain"), Loaded.Terrain, battle::MarchTerrain::OpenField);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionPresetUpdateTest, "RegimentBattle.MissionPresets.Update",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionPresetUpdateTest::RunTest(const FString& Parameters)
{
    const FMissionPresetTestFolder Folder;
    FMissionPreset Original;
    Original.Name = TEXT("Editable copy");
    FGuid Id;
    FText Error;
    if (!TestTrue(TEXT("Creates a copy"), RegimentMissionPresets::SaveCopy(Folder.Path, Original, Id, Error)))
        return false;

    FMissionPreset Edited = Original;
    Edited.Terrain = battle::MarchTerrain::StoneWalls;
    Edited.Roster[0].Swords = 22;
    TestTrue(TEXT("Updates the same copy"), RegimentMissionPresets::Save(Folder.Path, Id, Edited, Error));
    TestEqual(TEXT("Updating leaves only one copy"), RegimentMissionPresets::List(Folder.Path).Num(), 1);

    Edited.Roster[0].Swords = MissionMaxSwords + 1;
    TestFalse(TEXT("Rejects an invalid update"), RegimentMissionPresets::Save(Folder.Path, Id, Edited, Error));
    FMissionPreset Loaded;
    if (!TestTrue(TEXT("The copy still opens under its original identity"), RegimentMissionPresets::Load(Folder.Path, Id, Loaded, Error)))
        return false;
    TestEqual(TEXT("Keeps the valid update after a rejected save"), Loaded.Terrain, battle::MarchTerrain::StoneWalls);
    TestEqual(TEXT("The invalid troop change was never written"), Loaded.Roster[0].Swords, 22);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionPresetInvalidDataTest, "RegimentBattle.MissionPresets.InvalidData",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionPresetInvalidDataTest::RunTest(const FString& Parameters)
{
    const FMissionPresetTestFolder Folder;
    const FGuid BrokenId = FGuid::NewGuid();
    const FGuid FutureId = FGuid::NewGuid();
    const FGuid IncompleteId = FGuid::NewGuid();
    if (!TestTrue(TEXT("Writes a truncated fixture"), Folder.WriteFixture(BrokenId, TEXT("{\"name\":\"broken\""))) ||
        !TestTrue(TEXT("Writes a future-version fixture"), Folder.WriteFixture(FutureId,
            TEXT("{\"schema_version\":6,\"name\":\"future\"}"))) ||
        !TestTrue(TEXT("Writes an incomplete-roster fixture"), Folder.WriteFixture(IncompleteId,
            TEXT("{\"schema_version\":1,\"name\":\"incomplete\",\"terrain\":\"River\",\"regiments\":[]}"))))
        return false;

    FMissionPreset Output;
    Output.Name = TEXT("Current setup");
    Output.Terrain = battle::MarchTerrain::OpenField;
    Output.Roster[11].Mounted = 12;

    const FGuid InvalidIds[] = {BrokenId, FutureId, IncompleteId, FGuid{}};
    for (const FGuid Id : InvalidIds)
    {
        FText Error;
        TestFalse(TEXT("Rejects an invalid copy"), RegimentMissionPresets::Load(Folder.Path, Id, Output, Error));
        TestFalse(TEXT("Returns an explanation"), Error.IsEmpty());
        TestEqual(TEXT("Failed load preserves the name"), Output.Name, FString(TEXT("Current setup")));
        TestEqual(TEXT("Failed load preserves the terrain"), Output.Terrain, battle::MarchTerrain::OpenField);
        TestEqual(TEXT("Failed load preserves the army"), Output.Roster[11].Mounted, 12);
    }

    FMissionPreset Invalid;
    Invalid.Name = TEXT("Invalid");
    Invalid.Roster[0] = {77, 20, 1};
    FGuid SaveId;
    FText Error;
    TestFalse(TEXT("Rejects infantry stronger than 100 including staff"),
        RegimentMissionPresets::SaveCopy(Folder.Path, Invalid, SaveId, Error));
    TestFalse(TEXT("Explains invalid troop strength"), Error.IsEmpty());

    FMissionPreset Valid;
    Valid.Name = TEXT("Valid");
    TestFalse(TEXT("Reports a file used as the save directory"),
        RegimentMissionPresets::SaveCopy(
            Folder.Path / (BrokenId.ToString(EGuidFormats::Digits) + TEXT(".json")), Valid, SaveId, Error));
    TestFalse(TEXT("Explains the directory failure"), Error.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionPresetEraCopyTest, "RegimentBattle.MissionPresets.EraCopy",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionPresetEraCopyTest::RunTest(const FString& Parameters)
{
    const FMissionPresetTestFolder Folder;
    FMissionPreset EraMission;
    int32 EraMissions = 0;
    TSet<FGuid> BuiltInIds;
    for (const FMissionPresetListItem& Item : RegimentMissionPresets::BuiltIns())
    {
        TestFalse(TEXT("Built-in IDs are distinct"), BuiltInIds.Contains(Item.Id));
        BuiltInIds.Add(Item.Id);
        FMissionPreset Candidate;
        if (const auto* Era = RegimentEraCatalog::Find(TEXT("ancient"));
            Era && Item.Id == Era->MissionId && RegimentMissionPresets::LoadBuiltIn(Item.Id, Candidate))
        {
            TestTrue(TEXT("The ancient mission has a stable nonempty ID"), Item.Id.IsValid());
            TestTrue(TEXT("The ancient mission is listed as built in"), Item.bBuiltIn);
            EraMission = MoveTemp(Candidate);
            ++EraMissions;
        }
    }
    if (!TestEqual(TEXT("The ancient module adds one built-in mission"), EraMissions, 1))
        return false;
    TestEqual(TEXT("Rome is the default blue faction"), EraMission.Era.BlueFaction, FString(TEXT("rome")));
    TestEqual(TEXT("Carthage is the default orange faction"), EraMission.Era.OrangeFaction, FString(TEXT("carthage")));
    TestFalse(TEXT("The built-in mission has no editable copy identity"), EraMission.EditableCopyId.IsValid());
    TestEqual(TEXT("The battle takes place on an open field"), EraMission.Terrain, battle::MarchTerrain::OpenField);
    TestEqual(TEXT("Defeating the other faction is the objective"), EraMission.Objective.Goal, EMissionGoal::Eliminate);
    TestTrue(TEXT("The built-in starts with deployed regiments"), EraMission.StartsInBattle());
    TestTrue(TEXT("Regiment tactics are enabled by default"), EraMission.bRegimentTactics);
    TestFalse(TEXT("Risky volley is disabled by default"), EraMission.bRiskyVolley);
    TestEqual(TEXT("Uses the authored blue formation"), EraMission.Roster[0].Swords, 30);
    TestEqual(TEXT("Uses the authored orange formation"), EraMission.Roster[MissionRegimentsPerTeam].Spearmen, 17);
    TestEqual(TEXT("Uses the authored blue starting position"), EraMission.Roster[0].StartX.value_or(0.f), -23.f);
    TestEqual(TEXT("Uses the authored orange starting position"), EraMission.Roster[MissionRegimentsPerTeam].StartX.value_or(0.f), 23.f);

    EraMission.Name = TEXT("Ancient alternate setup");
    EraMission.Field = {220, 140};
    Swap(EraMission.Era.BlueFaction, EraMission.Era.OrangeFaction);
    EraMission.Roster[0].Swords = 11;
    EraMission.bRegimentTactics = true;
    EraMission.bRiskyVolley = true;
    FGuid CopyId;
    FText Error;
    if (!TestTrue(TEXT("Saves an edited ancient setup"), RegimentMissionPresets::SaveCopy(Folder.Path, EraMission, CopyId, Error)))
        return false;

    FString Contents;
    TSharedPtr<FJsonObject> Json;
    const FString Filename = Folder.Path / (CopyId.ToString(EGuidFormats::Digits) + TEXT(".json"));
    if (!TestTrue(TEXT("Parses the saved era JSON"), FFileHelper::LoadFileToString(Contents, *Filename) &&
        FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Contents), Json)))
        return false;
    TestEqual(TEXT("Writes schema 3 for a selected era"), Json->GetIntegerField(TEXT("schema_version")), 3);

    FMissionPreset Loaded;
    if (!TestTrue(TEXT("Reopens the edited ancient setup"), RegimentMissionPresets::Load(Folder.Path, CopyId, Loaded, Error)))
        return false;
    TestEqual(TEXT("Persists the era ID"), Loaded.Era.Id, FString(TEXT("ancient")));
    TestEqual(TEXT("Persists the module version"), Loaded.Era.Version, EraMission.Era.Version);
    TestEqual(TEXT("Persists the chosen blue faction"), Loaded.Era.BlueFaction, FString(TEXT("carthage")));
    TestEqual(TEXT("Persists the chosen orange faction"), Loaded.Era.OrangeFaction, FString(TEXT("rome")));
    TestEqual(TEXT("A version 3 copy retains the custom field width"), Loaded.Field.width_m, 220);
    TestEqual(TEXT("A version 3 copy retains the custom field depth"), Loaded.Field.height_m, 140);
    TestEqual(TEXT("Persists edits to the roster"), Loaded.Roster[0].Swords, 11);
    TestTrue(TEXT("Schema 3 copies resolve mounted and ranged profiles from each faction"),
        Loaded.Roster[2].MountedClass == ERegimentMountClass::FactionDefault &&
        Loaded.Roster[0].RangedClass == ERegimentRangedClass::FactionDefault);
    TestTrue(TEXT("Persists a tactical override"), Loaded.bRiskyVolley);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionPresetTroopProfilesTest, "RegimentBattle.MissionPresets.TroopProfiles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionPresetTroopProfilesTest::RunTest(const FString&)
{
    const FMissionPresetTestFolder Folder;
    const struct
    {
        const TCHAR* Era;
        int32 RangedSlot;
        ERegimentRangedClass RangedClass;
        battle::RangedWeapon Weapon;
        uint32 Ammo;
        int32 LightSlot;
        int32 HeavySlot;
    } Cases[] = {
        {TEXT("ancient"), 0, ERegimentRangedClass::Javelin, battle::RangedWeapon::Javelin, 3, 2, 8},
        {TEXT("high_medieval"), 6, ERegimentRangedClass::Crossbow, battle::RangedWeapon::Crossbow, 8, 8, 2},
    };
    for (const auto& Case : Cases)
    {
        const auto* Era = RegimentEraCatalog::Find(Case.Era);
        FMissionPreset Preset;
        if (!TestNotNull(Case.Era, Era) ||
            !TestTrue(TEXT("Loads the era mission"), RegimentMissionPresets::LoadBuiltIn(Era->MissionId, Preset)))
            return false;
        Preset.Roster[Case.RangedSlot].RangedClass = Case.RangedClass;
        Preset.Roster[Case.LightSlot].MountedClass = ERegimentMountClass::Light;
        Preset.Roster[Case.HeavySlot].MountedClass = ERegimentMountClass::Heavy;
        Preset.Name = FString::Printf(TEXT("Проверка профилей · %s"), Case.Era);
        FGuid Id;
        FText Error;
        FMissionPreset Loaded;
        if (!TestTrue(TEXT("Saves the explicit troop selections"), RegimentMissionPresets::SaveCopy(Folder.Path, Preset, Id, Error)) ||
            !TestTrue(TEXT("Reloads the explicit troop selections"), RegimentMissionPresets::Load(Folder.Path, Id, Loaded, Error)))
        {
            AddError(Error.ToString());
            return false;
        }
        TestTrue(TEXT("Era-filtered listing includes the saved selection"),
            RegimentMissionPresets::ListForEra(Folder.Path, Case.Era).ContainsByPredicate(
                [Id](const FMissionPresetListItem& Item) { return Item.Id == Id; }));
        TestTrue(TEXT("Keeps the explicit ranged choice"), Loaded.Roster[Case.RangedSlot].RangedClass == Case.RangedClass);
        TestTrue(TEXT("Keeps both explicit cavalry classes"),
            Loaded.Roster[Case.LightSlot].MountedClass == ERegimentMountClass::Light &&
            Loaded.Roster[Case.HeavySlot].MountedClass == ERegimentMountClass::Heavy);

        const auto Opening = MakeMissionOpening(Loaded.Roster, Loaded.Terrain, Loaded.Field, Loaded.FigureTarget);
        const auto Scenario = BuildPresetBattle(Loaded, Opening, EMissionDeployment::AuthoredStart);
        const auto RangedId = battle::RegimentId{uint64(Case.RangedSlot + 1)};
        const auto LightId = battle::RegimentId{uint64(Case.LightSlot + 1)};
        const auto HeavyId = battle::RegimentId{uint64(Case.HeavySlot + 1)};
        int32 Shooters = 0, Light = 0, Heavy = 0;
        for (const auto& Unit : Scenario.units)
        {
            if (Unit.regiment == RangedId && Unit.archer)
            {
                ++Shooters;
                TestTrue(TEXT("BattleCore receives ranged weapon identity"), Unit.ranged_weapon == Case.Weapon);
                TestEqual(TEXT("BattleCore receives the rulebook's stock per soldier"), Unit.ammunition, Case.Ammo);
            }
            if (Unit.regiment == LightId)
            {
                ++Light;
                TestTrue(TEXT("Light regiment consists of light cavalry"), Unit.troop == battle::UnitTroop::Mounted &&
                    Unit.cavalry == battle::CavalryClass::Light);
            }
            if (Unit.regiment == HeavyId)
            {
                ++Heavy;
                TestTrue(TEXT("Heavy regiment consists of heavy cavalry"), Unit.troop == battle::UnitTroop::Mounted &&
                    Unit.cavalry == battle::CavalryClass::Heavy);
            }
        }
        TestEqual(TEXT("Ranged strength reaches the scenario"), Shooters, Loaded.Roster[Case.RangedSlot].Archers);
        TestEqual(TEXT("Light cavalry strengths include command staff"), Light, Loaded.Roster[Case.LightSlot].Total());
        TestEqual(TEXT("Heavy cavalry strengths include command staff"), Heavy, Loaded.Roster[Case.HeavySlot].Total());
        TestTrue(TEXT("BattleCore accepts the reloaded era scenario"), bool(battle::CreateWorld(Scenario, 42)));

        Loaded.Roster[Case.RangedSlot].RangedClass = Case.Weapon == battle::RangedWeapon::Javelin
            ? ERegimentRangedClass::Crossbow : ERegimentRangedClass::Sling;
        TestFalse(TEXT("Rejects a troop profile outside the faction's catalogue"), RegimentMissionPresets::Validate(Loaded, Error));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentLooseRangedPresetTest, "RegimentBattle.MissionPresets.LooseRangedInfantry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentLooseRangedPresetTest::RunTest(const FString&)
{
    const auto* Era = RegimentEraCatalog::Find(TEXT("high_medieval"));
    FMissionPreset Preset;
    if (!TestNotNull(TEXT("Medieval era"), Era) ||
        !TestTrue(TEXT("Loads the medieval mission"), RegimentMissionPresets::LoadBuiltIn(Era->MissionId, Preset)))
        return false;
    auto& Bow = Preset.Roster[0];
    Bow.Archers += Bow.Swords + Bow.Spearmen;
    Bow.Swords = Bow.Spearmen = 0;
    auto& Crossbow = Preset.Roster[MissionRegimentsPerTeam];
    Crossbow.Archers += Crossbow.Swords + Crossbow.Spearmen;
    Crossbow.Swords = Crossbow.Spearmen = 0;
    Crossbow.RangedClass = ERegimentRangedClass::Crossbow;

    const auto Opening = MakeMissionOpening(Preset);
    const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
    auto Result = battle::CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("The custom ranged formations deploy"), bool(Result)))
        return false;
    const auto* Mixed = battle::FindRegiment(Result.value, {2});
    if (!TestNotNull(TEXT("Mixed infantry regiment"), Mixed))
        return false;
    TestFalse(TEXT("Mixed melee and ranged ranks retain formed drill"), Mixed->loose_skirmish);
    for (const auto& [Id, Weapon] : {std::pair{battle::RegimentId{1}, battle::RangedWeapon::Bow},
        std::pair{battle::RegimentId{MissionRegimentsPerTeam + 1}, battle::RangedWeapon::Crossbow}})
    {
        const auto* Regiment = battle::FindRegiment(Result.value, Id);
        if (!TestNotNull(TEXT("Dedicated ranged regiment"), Regiment))
            continue;
        const auto March = std::ranges::find(Opening, Id, &battle::MarchRegiment::id);
        if (!TestTrue(TEXT("The regiment appears on the march board"), March != Opening.end()))
            continue;
        TestTrue(TEXT("The dedicated ranged formations use loose-order tactics"), Regiment->loose_skirmish);
        TestTrue(TEXT("They deploy more widely in battle and on the march board"),
            Regiment->formation.spacing_m > Mixed->formation.spacing_m &&
            March->formation.spacing_m == Regiment->formation.spacing_m);
        TestTrue(TEXT("Their projectiles retain the chosen weapon"), std::ranges::any_of(Result.value.units,
            [Id, Weapon](const auto& Unit) { return Unit.regiment == Id && Unit.ranged_weapon == Weapon; }));
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentNapoleonicBayonetFireTest, "RegimentBattle.MissionPresets.NapoleonicBayonetFire",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentNapoleonicBayonetFireTest::RunTest(const FString&)
{
    const auto* Era = RegimentEraCatalog::Find(TEXT("napoleonic"));
    FMissionPreset Preset;
    if (!TestNotNull(TEXT("Napoleonic era"), Era) ||
        !TestTrue(TEXT("Loads the Napoleonic mission"), RegimentMissionPresets::LoadBuiltIn(Era->MissionId, Preset)))
        return false;
    const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
    bool bSawBayonetInfantry = false;
    for (const auto& Unit : Scenario.units)
    {
        if (!Unit.regiment || Unit.archer || std::ranges::find(Scenario.officers, Unit.id,
            &battle::OfficerSpec::unit) != Scenario.officers.end())
            continue;
        const auto FactionId = MissionTeam(int32(Unit.regiment.value - 1)) == 0 ? Preset.Era.BlueFaction : Preset.Era.OrangeFaction;
        const auto* Faction = RegimentEraCatalog::FindFaction(*Era, FactionId);
        if (!RegimentShowsBayonetMusket(Unit, Faction))
            continue;
        bSawBayonetInfantry = true;
        const auto Role = Unit.troop == battle::UnitTroop::Spearman ? ERegimentEraRole::Spearmen : ERegimentEraRole::Swords;
        const auto& Profile = Faction->Troops[int32(Role)];
        if (!TestTrue(TEXT("The bayonet kit declares its own firearm"), Profile.SecondaryFirearm.IsSet()))
            continue;
        TestTrue(TEXT("The individual inherits the bayonet kit's own firearm and ammunition"),
            Unit.ranged_weapon == battle::RangedWeapon::Musket && Unit.ranged_attack &&
            Unit.ammunition == Profile.SecondaryFirearm->Ammunition &&
            Unit.ranged_attack->range == Profile.SecondaryFirearm->Weapon.range &&
            Unit.ranged_attack->cooldown_ticks == Profile.SecondaryFirearm->Weapon.cooldown_ticks &&
            Unit.ranged_attack->range > Unit.weapon.range);
    }
    TestTrue(TEXT("The roster includes infantry with a bayonet kit"), bSawBayonetInfantry);
    TestTrue(TEXT("BattleCore accepts the complete musket roster"), bool(battle::CreateWorld(Scenario, 42)));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionHistoricalCavalryTest, "RegimentBattle.MissionPresets.HistoricalCavalry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionHistoricalCavalryTest::RunTest(const FString&)
{
    const struct
    {
        const TCHAR* Era;
        const TCHAR* Faction;
        int32 Slot;
        ERegimentMountClass Selection;
        battle::CavalryClass Cavalry;
        const TCHAR* Name;
        uint32 Javelins;
        uint32 FirearmRounds;
        ERegimentFirearmKind FirearmKind = ERegimentFirearmKind::Musket;
        float FirearmRange = 0.f;
        battle::Tick ReloadTicks = 0;
    } Cases[] = {
        {TEXT("ancient"), TEXT("carthage"), 8, ERegimentMountClass::Light, battle::CavalryClass::Light,
            TEXT("Нумидийская лёгкая конница"), 3, 0},
        {TEXT("high_medieval"), TEXT("livonian_order"), 8, ERegimentMountClass::Heavy, battle::CavalryClass::Heavy,
            TEXT("Ливонские орденские рыцари"), 0, 0},
        {TEXT("napoleonic"), TEXT("france"), 3, ERegimentMountClass::Heavy, battle::CavalryClass::Heavy,
            TEXT("Французские кирасиры"), 0, 0},
        {TEXT("napoleonic"), TEXT("russia"), 9, ERegimentMountClass::Light, battle::CavalryClass::Light,
            TEXT("Донские казаки"), 0, 0},
        {TEXT("napoleonic"), TEXT("britain"), 3, ERegimentMountClass::Light, battle::CavalryClass::Light,
            TEXT("Британские лёгкие драгуны"), 0, 8, ERegimentFirearmKind::Carbine, 45.f, 320},
        {TEXT("napoleonic"), TEXT("britain"), 3, ERegimentMountClass::Heavy, battle::CavalryClass::Heavy,
            TEXT("Шотландские серые драгуны"), 0, 6, ERegimentFirearmKind::Pistol, 30.f, 280},
        {TEXT("napoleonic"), TEXT("portugal"), 3, ERegimentMountClass::Heavy, battle::CavalryClass::Heavy,
            TEXT("Драгуны Энтре-Дору-и-Минью"), 0, 8, ERegimentFirearmKind::Carbine, 45.f, 320}
    };
    for (const auto& Case : Cases)
    {
        const auto* Era = RegimentEraCatalog::Find(Case.Era);
        FMissionPreset Preset;
        if (!TestNotNull(Case.Era, Era) ||
            !TestTrue(TEXT("Loads the era mission"), RegimentMissionPresets::LoadBuiltIn(Era->MissionId, Preset)))
            return false;
        (Case.Slot < MissionRegimentsPerTeam ? Preset.Era.BlueFaction : Preset.Era.OrangeFaction) = Case.Faction;
        Preset.Roster[Case.Slot].MountedClass = Case.Selection;

        const auto Opening = MakeMissionOpening(Preset.Roster, Preset.Terrain, Preset.Field, Preset.FigureTarget);
        const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
        const auto* Faction = RegimentEraCatalog::FindFaction(*Era, Case.Faction);
        const auto* Profile = Faction ? RegimentEraCatalog::MountedTroop(*Faction, Case.Selection) : nullptr;
        const auto Regiment = battle::RegimentId{uint64(Case.Slot + 1)};
        int32 Riders = 0;
        for (const auto& Unit : Scenario.units)
        {
            if (Unit.regiment != Regiment || std::ranges::any_of(Scenario.officers, [&](const auto& Officer) {
                return Officer.unit == Unit.id;
            }))
                continue;
            ++Riders;
            TestEqual(TEXT("The named profile reaches each line rider"), FString(UTF8_TO_TCHAR(Unit.name.c_str())),
                FString(Case.Name));
            TestTrue(TEXT("The profile supplies the selected cavalry class"), Unit.cavalry == Case.Cavalry);
            TestTrue(TEXT("Classified riders retain their mounted melee role"),
                Unit.troop == battle::UnitTroop::Mounted && !Unit.archer && Unit.weapon.range < 4.f);
            TestEqual(TEXT("Each rider carries the ammunition from its own profile"),
                Unit.ammunition, Case.Javelins + Case.FirearmRounds);
            if (Case.Javelins)
                TestTrue(TEXT("Javelins have a separate longer-range weapon"),
                    Unit.ranged_weapon == battle::RangedWeapon::Javelin && Unit.ranged_attack &&
                    Unit.ranged_attack->range > Unit.weapon.range);
            else if (Case.FirearmRounds)
            {
                TestTrue(TEXT("The dragoon keeps its blade and carries a distinct secondary firearm"),
                    Unit.ranged_weapon == battle::RangedWeapon::Musket && Unit.ranged_attack &&
                    Unit.ranged_attack->range == Case.FirearmRange && Unit.ranged_attack->cooldown_ticks == Case.ReloadTicks);
                const auto* Firearm = RegimentMountedFirearm(Unit, Profile);
                TestTrue(TEXT("The deployed rider selects the configured handgun model and label"),
                    Firearm && Firearm->Kind == Case.FirearmKind && !Firearm->Name.IsEmpty());
                TestFalse(TEXT("The dragoon firearm carries no bayonet"), RegimentShowsBayonetMusket(Unit, Faction));
            }
            else
                TestTrue(TEXT("Melee cavalry has no firearm or ammunition"), !Unit.ranged_attack &&
                    Unit.ranged_weapon == battle::RangedWeapon::None && !RegimentMountedFirearm(Unit, Profile));
        }
        TestTrue(TEXT("The player can field the selected riders"), Riders > 0 && bool(battle::CreateWorld(Scenario, 42)));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionPresetEraInvalidTest, "RegimentBattle.MissionPresets.InvalidEra",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionPresetEraInvalidTest::RunTest(const FString& Parameters)
{
    const FMissionPresetTestFolder Folder;
    const FGuid Id = FGuid::NewGuid();
    const TCHAR* InvalidSelections[] = {
        TEXT(""),
        TEXT(",\"era\":{\"id\":\"ancient\",\"blue_faction\":\"rome\",\"orange_faction\":\"carthage\"}"),
        TEXT(",\"era\":{\"id\":\"ancient\",\"version\":0.5,\"blue_faction\":\"rome\",\"orange_faction\":\"carthage\"}"),
        TEXT(",\"era\":{\"id\":\"ancient\",\"version\":1000000,\"blue_faction\":\"rome\",\"orange_faction\":\"carthage\"}"),
        TEXT(",\"era\":{\"id\":\"ancient\",\"version\":1,\"blue_faction\":\"unknown\",\"orange_faction\":\"carthage\"}"),
        TEXT(",\"era\":{\"id\":\"ancient\",\"version\":1,\"blue_faction\":\"rome\"}"),
        TEXT(",\"era\":{\"id\":\"unknown\",\"version\":1,\"blue_faction\":\"rome\",\"orange_faction\":\"carthage\"}"),
    };
    for (const TCHAR* Invalid : InvalidSelections)
    {
        const FString Details = FString(TEXT(",\"objective\":{\"goal\":\"Eliminate\",\"time_limit_seconds\":90,\"crossing\":1,\"required_regiments\":1,\"crossing_team\":0},\"briefing\":\"\",\"sources\":[]")) + Invalid;
        const FString Fixture = PresetFixture(3, TEXT(",\"enabled\":true,\"group\":1"), *Details);
        if (!TestTrue(TEXT("Writes the fixture"), Folder.WriteFixture(Id, *Fixture)))
            return false;
        FMissionPreset Loaded;
        Loaded.Name = TEXT("Current setup");
        FText Error;
        TestFalse(FString::Printf(TEXT("Rejects invalid era metadata [%s]"), Invalid),
            RegimentMissionPresets::Load(Folder.Path, Id, Loaded, Error));
        TestFalse(TEXT("Explains invalid era metadata"), Error.IsEmpty());
        TestEqual(TEXT("Rejected input preserves the current setup"), Loaded.Name, FString(TEXT("Current setup")));
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentRedoubtOpeningTest, "RegimentBattle.MissionPresets.RedoubtOpening",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentRedoubtOpeningTest::RunTest(const FString&)
{
    using namespace battle;
    for (const bool bNarva : {true, false})
    {
        FGuid Id;
        FGuid::ParseExact(bNarva ? TEXT("845BCC52B6655AA6A8E314640A1E99B2") :
            TEXT("655310A048854A4ABDE3DE489EE8DA84"), EGuidFormats::Digits, Id);
        FMissionPreset Preset;
        if (!TestTrue(TEXT("The historical redoubt preset loads"), RegimentMissionPresets::LoadBuiltIn(Id, Preset)))
            continue;
        const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
        const auto World = CreateWorld(Scenario, 42);
        if (!TestTrue(TEXT("The full authored armies deploy"), bool(World)))
            continue;

        TSet<const Obstacle*> InfantryWorks;
        TMap<const Obstacle*, int32> GunWorks;
        bool bCentralLaneOpen = true;
        for (const auto& Regiment : World.value.regiments)
        {
            const auto& Entry = Preset.Roster[Regiment.id.value - 1];
            if (!bNarva)
            {
                const auto Authored = MissionStartingPosition(int32(Regiment.id.value - 1), Entry, Preset.Field);
                TestTrue(TEXT("Poltava companies deploy at their authored coordinates"),
                    Distance(Regiment.pose.position, Authored) < .01f);
            }
            if (Regiment.team != 1)
            {
                if (bNarva)
                    TestTrue(TEXT("Swedish companies start well west of the works"), Regiment.pose.position.x <= -120.f);
                continue;
            }
            const auto Foot = Footprint(Regiment);
            const auto Position = Regiment.pose.position;
            const auto FitsInside = [&](const Obstacle& Work)
            {
                return Work.feature == TerrainFeature::RedoubtInterior &&
                    Position.x - Foot.depth_m * .5f >= Work.min_x && Position.x + Foot.depth_m * .5f <= Work.max_x &&
                    Position.y - Foot.width_m * .5f >= Work.min_y && Position.y + Foot.width_m * .5f <= Work.max_y;
            };
            const auto Station = std::ranges::find_if(Scenario.obstacles, FitsInside);
            if (Station == Scenario.obstacles.end())
                continue;
            TestTrue(TEXT("Redoubt defenders face the attack from the west"), Forward(Regiment.pose.yaw).x < -.99f);
            if (Entry.Platform == BattlePlatform::FieldGun)
            {
                for (const auto& Unit : World.value.units)
                    if (Unit.regiment == Regiment.id && Unit.platform == BattlePlatform::FieldGun)
                        TestFalse(TEXT("The gunner can fire through the work's opening"),
                            EvaluateTerrainShot(Unit.pose.position, Unit.pose.position + Forward(Unit.pose.yaw) * 36.f,
                                Scenario.obstacles).blocked);
                GunWorks.FindOrAdd(&*Station) += int32(std::ranges::count_if(World.value.units, [&](const UnitState& Unit)
                {
                    return Unit.regiment == Regiment.id && Unit.platform == BattlePlatform::FieldGun &&
                        Unit.pose.position.x >= Station->min_x && Unit.pose.position.x <= Station->max_x &&
                        Unit.pose.position.y >= Station->min_y && Unit.pose.position.y <= Station->max_y;
                }));
            }
            else if (!Entry.bCavalry)
                InfantryWorks.Add(&*Station);
            if (bNarva && FMath::Abs(Position.y) - Foot.width_m * .5f < 18.f)
                bCentralLaneOpen = false;
        }
        const int32 WorkCount = bNarva ? 2 : 10;
        TestEqual(TEXT("Russian infantry wholly occupies every work"), InfantryWorks.Num(), WorkCount);
        TestEqual(TEXT("Artillery occupies every work"), GunWorks.Num(), WorkCount);
        for (const auto& Pair : GunWorks)
        {
            TestEqual(TEXT("Each work fields its full battery"), Pair.Value, bNarva ? 3 : 2);
            TestTrue(TEXT("Each battery shares its work with an infantry garrison"), InfantryWorks.Contains(Pair.Key));
        }
        if (bNarva)
        {
            namespace Command = battle::command;
            const auto& Setup = *Scenario.command_setup;
            int32 PostedGuards = 0;
            for (const auto& Task : Setup.missions)
            {
                if (Task.action != Command::TaskKind::HoldArea)
                    continue;
                const auto Group = std::ranges::find(Setup.hierarchy.nodes, Task.recipient, &Command::CommandNode::id);
                if (Group == Setup.hierarchy.nodes.end() || Group->team != 1 || Group->children.size() != 1)
                    continue;
                const auto Leaf = std::ranges::find(Setup.hierarchy.nodes, Group->children.front(), &Command::CommandNode::id);
                const auto* Guard = Leaf != Setup.hierarchy.nodes.end() ? FindRegiment(World.value, Leaf->regiment) : nullptr;
                if (Guard && InfantryWorks.Contains(RedoubtInteriorAt(Scenario.obstacles, Guard->pose.position)))
                {
                    TestTrue(TEXT("The guard holds its posted position without pursuit"),
                        Distance(Guard->pose.position, Task.intent.objective_position) < .01f && !Task.authority.may_pursue);
                    ++PostedGuards;
                }
            }
            TestEqual(TEXT("Both guards have independent standing orders"), PostedGuards, 2);
            TestTrue(TEXT("The Swedish center keeps its lane through the two works"), bCentralLaneOpen);
            TestTrue(TEXT("Breakthrough still belongs to Swedish group two and ends behind the line"),
                Preset.Objective.Goal == EMissionGoal::Breakthrough && Preset.Objective.CrossingTeam == 0 &&
                Preset.Objective.Breakthrough && Preset.Objective.Breakthrough->Group == 2 &&
                Scenario.objective && Scenario.objective->center.x == 115.f);
        }
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentCastillonBatteryTest, "RegimentBattle.MissionPresets.CastillonBattery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentCastillonBatteryTest::RunTest(const FString&)
{
    using namespace battle;
    FMissionPreset Preset;
    const FGuid Id(0x6CA83B63, 0x40274A0B, 0x92DBBDC6, 0xDCDBE4AD);
    if (!TestTrue(TEXT("Castillon loads with French and English forces"),
        RegimentMissionPresets::LoadBuiltIn(Id, Preset)))
        return false;
    const auto* Era = RegimentEraCatalog::Find(TEXT("late_medieval"));
    if (!TestNotNull(TEXT("The late medieval era loads"), Era))
        return false;
    for (const auto& Faction : Era->Factions)
        TestTrue(Faction.Name + TEXT(" has the appropriate siege platforms"),
            (RegimentEraCatalog::PlatformTroop(Faction, BattlePlatform::FieldGun) != nullptr) ==
            (Faction.Id == TEXT("france")));

    const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
    const auto Created = CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("The entire Castillon scenario deploys"), bool(Created)))
        return false;
    const auto& World = Created.value;
    int32 Guns = 0;
    TSet<uint64> Companies;
    std::vector<FormationBlock> Stations;
    for (const auto& Unit : World.units)
    {
        if (Unit.platform != BattlePlatform::FieldGun)
            continue;
        ++Guns;
        const auto* Regiment = FindRegiment(World, Unit.regiment);
        if (!TestNotNull(TEXT("Each cannon belongs to a deployed company"), Regiment))
            continue;
        TestEqual(TEXT("Only the French deploy artillery"), Regiment->team, 0);
        const auto* Interior = RedoubtInteriorAt(Scenario.obstacles, Regiment->pose.position);
        if (!TestNotNull(TEXT("The battery deploys within the camp"), Interior))
            continue;
        const auto Size = Footprint(*Regiment);
        if (!Companies.Contains(Regiment->id.value))
        {
            Companies.Add(Regiment->id.value);
            Stations.push_back({Regiment->pose, Size});
        }
        for (const float Rank : {-1.f, 1.f})
            for (const float File : {-1.f, 1.f})
                TestTrue(TEXT("The full battery fits in the camp"), RedoubtInteriorAt(Scenario.obstacles,
                    Regiment->pose.position + Forward(Regiment->pose.yaw) * Rank * .5f * Size.depth_m +
                    Right(Regiment->pose.yaw) * File * .5f * Size.width_m) == Interior);
        TestTrue(TEXT("The cannon itself starts inside the camp"),
            RedoubtInteriorAt(Scenario.obstacles, Unit.pose.position) == Interior);
        TestFalse(TEXT("The cannon has a clear opening through the bank"),
            EvaluateTerrainShot(Unit.pose.position, Unit.pose.position + Forward(Unit.pose.yaw) * 36.f,
                Scenario.obstacles).blocked);
    }
    for (const auto& Regiment : World.regiments)
    {
        if (Regiment.team == 1)
            TestTrue(TEXT("Talbot approaches from beyond the immediate camp entrance"), Regiment.pose.position.x >= 85.f);
        else if (Companies.Contains(Regiment.id.value))
            TestTrue(TEXT("The French infantry supports each gun station"), std::ranges::any_of(World.regiments,
                [&](const auto& Infantry)
                {
                    const auto& UnitEntry = Preset.Roster[Infantry.id.value - 1];
                    return Infantry.team == 0 && !UnitEntry.bCavalry && UnitEntry.Platform == BattlePlatform::None &&
                        Distance(Infantry.pose.position, Regiment.pose.position) < 25.f;
                }));
    }
    TestEqual(TEXT("Four camp guns are deployed"), Guns, 4);
    TestEqual(TEXT("The guns are spread between two stations"), Companies.Num(), 2);
    const auto Nav = MakeMissionNavigation(MarchObstacles(Preset.Terrain, Preset.Field), Preset.Field);
    TestTrue(TEXT("A regiment can enter between the gun companies"), Nav.CanTraverse(
        {{28.f, 0.f, 0.f}, Pi}, {{-35.f, 0.f, 0.f}, Pi}, {20.f, 20.f}, Stations));
    const auto* France = RegimentEraCatalog::FindFaction(*Era, TEXT("france"));
    const auto* Bombard = France ? RegimentEraCatalog::PlatformTroop(*France, BattlePlatform::FieldGun) : nullptr;
    if (TestNotNull(TEXT("France fields a late medieval camp cannon"), Bombard))
        TestEqual(TEXT("The field profile retains the early cannon's name"),
            RegimentEraCatalog::FieldGunProfile(*Bombard, FieldGunClass::Heavy).Name, Bombard->Name);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDedicatedHistoricalTerrainTest, "RegimentBattle.MissionPresets.DedicatedHistoricalTerrain",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDedicatedHistoricalTerrainTest::RunTest(const FString&)
{
    const FString Directory = FPaths::ProjectContentDir() / TEXT("Battle/HistoricalPresets");
    const struct
    {
        const TCHAR* Id;
        battle::MarchTerrain Terrain;
    } Cases[] = {
        {TEXT("FD67C93DB19B57598941C25169B7EBFF"), battle::MarchTerrain::Thermopylae},
        {TEXT("458A83AA2AFE423F8A6DE3E17F556DBC"), battle::MarchTerrain::Issus},
        {TEXT("E7EC562E317D5FADA49C380D1E3684AE"), battle::MarchTerrain::Alesia},
        {TEXT("120A3C1B7539440E8D53A2A671463891"), battle::MarchTerrain::Chaeronea},
        {TEXT("CF730162A275449991AFABD448FFA2B8"), battle::MarchTerrain::Hydaspes},
        {TEXT("47EB0F39FBB54ECCA5CC7C9744028A40"), battle::MarchTerrain::Granicus},
        {TEXT("831D2E85792C5DFCAFBF95C9977A4114"), battle::MarchTerrain::Fraustadt},
        {TEXT("2DB8DD75301050769300FF906C1C84DE"), battle::MarchTerrain::Kliszow},
        {TEXT("8DCBBD50057A5ECABAE1A0A58D94849D"), battle::MarchTerrain::Bouvines},
        {TEXT("E9487555480B53DDB55F05CEE1885F45"), battle::MarchTerrain::Hastings},
        {TEXT("3C6B98A848E1574FB7B55AAC7B34E809"), battle::MarchTerrain::Patay},
        {TEXT("22E674A16632562B9E4F1718E52E2859"), battle::MarchTerrain::Bosworth},
        {TEXT("6CA83B6340274A0B92DBBDC6DCDBE4AD"), battle::MarchTerrain::Castillon},
        {TEXT("33BC0C6F226A508195759648C085EA58"), battle::MarchTerrain::Jena},
        {TEXT("99B894D5BDAE4DEC91627D84D24FE7C9"), battle::MarchTerrain::Marengo},
        {TEXT("6DC62DF89CFA521AB4829690956C5B22"), battle::MarchTerrain::Wachau},
        {TEXT("A938BFE636485BD3A1B7DBA8251D74B4"), battle::MarchTerrain::Nordlingen},
        {TEXT("F63E551F8B3152D399681B394B5F531A"), battle::MarchTerrain::Rocroi},
        {TEXT("6D7EE25807D4514B8F6C6E69A2C87431"), battle::MarchTerrain::Mikatagahara},
        {TEXT("1AB2126AA76C5916B8E82E65A7F3C978"), battle::MarchTerrain::Okehazama},
        {TEXT("478F6CC7240352E4A8BA99FCF4DF769A"), battle::MarchTerrain::Austerlitz},
        {TEXT("B60CD12CBABE4FF6894C48ECB4F96421"), battle::MarchTerrain::Crecy},
    };
    for (const auto& Case : Cases)
    {
        const FString Label = RegimentMissionPresets::TerrainKey(Case.Terrain);
        FGuid Id;
        FGuid::ParseExact(Case.Id, EGuidFormats::Digits, Id);
        FMissionPreset Disk, BuiltIn;
        FText Error;
        if (!RegimentMissionPresets::Load(Directory, Id, Disk, Error))
        {
            AddError(Label + TEXT(" preset: ") + Error.ToString());
            continue;
        }
        if (!TestTrue(Label + TEXT(" built-in loads"), RegimentMissionPresets::LoadBuiltIn(Id, BuiltIn)))
            continue;
        TestTrue(Label + TEXT(" keeps its terrain through built-in loading"), Disk.Terrain == Case.Terrain &&
            BuiltIn.Terrain == Case.Terrain && battle::MarchUsesDetailedTerrain(BuiltIn.Terrain));
        TestFalse(Label + TEXT(" has map sources"), BuiltIn.Sources.IsEmpty());
        const auto Scenario = BuildPresetBattle(BuiltIn, MakeMissionOpening(BuiltIn), EMissionDeployment::AuthoredStart);
        const auto AreaFields = [](const battle::Obstacle& Area)
        {
            return std::tie(Area.min_x, Area.min_y, Area.max_x, Area.max_y, Area.feature, Area.blocks_projectiles);
        };
        TestTrue(Label + TEXT(" shares terrain across editor and battle"),
            std::ranges::equal(Scenario.obstacles, battle::MarchTerrainAreas(Case.Terrain, BuiltIn.Field),
                std::ranges::equal_to{}, AreaFields, AreaFields) &&
            Scenario.hill == battle::MarchHill(Case.Terrain, BuiltIn.Field));
        TestTrue(Label + TEXT(" deploys its authored forces"), bool(battle::CreateWorld(Scenario, 42)));
        if (BuiltIn.Objective.Goal == EMissionGoal::HillHold && Scenario.hill)
            TestTrue(Label + TEXT(" has a reachable height objective"), battle::HillObjectiveCrest(*Scenario.hill).has_value());
        if (BuiltIn.Objective.Goal == EMissionGoal::Crossing)
            TestTrue(Label + TEXT(" uses a ford for the crossing objective"),
                battle::MarchCrossingsFor(Case.Terrain)[BuiltIn.Objective.Crossing].ford);
        if (Case.Terrain == battle::MarchTerrain::Crecy)
        {
            Disk.Objective.Goal = EMissionGoal::HillHold;
            TestTrue(TEXT("Older custom Crecy presets can still hold the crest"),
                RegimentMissionPresets::Validate(Disk, Error));
        }
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHistoricalMissionsTest, "RegimentBattle.MissionPresets.HistoricalBattles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHistoricalMissionsTest::RunTest(const FString& Parameters)
{
    const auto BuiltIns = RegimentMissionPresets::BuiltIns();
    const FMissionPresetTestFolder Folder;
    const struct
    {
        FGuid Id;
        const TCHAR* Era;
        const TCHAR* Blue;
        const TCHAR* Orange;
        int32 RegimentCount;
    } Cases[] = {
        {FGuid(0xBD8E7423, 0xCDA541E0, 0xAD6DAF78, 0xD4C9F547), TEXT("ancient"), TEXT("rome"), TEXT("carthage"), 35},
        {FGuid(0x8E7D530F, 0x47E5433E, 0x92ED12CA, 0x13FD89C8), TEXT("high_medieval"), TEXT("rus"), TEXT("livonian_order"), 8}
    };
    TSet<battle::MarchTerrain> Terrains;
    for (const auto& Case : Cases)
    {
        const auto* Item = BuiltIns.FindByPredicate([&](const auto& Candidate) { return Candidate.Id == Case.Id; });
        if (!TestTrue(TEXT("Historical battle appears as a built-in mission"), Item && Item->bBuiltIn))
            continue;

        FMissionPreset Preset;
        if (!TestTrue(TEXT("The built-in historical battle loads"), RegimentMissionPresets::LoadBuiltIn(Case.Id, Preset)))
            continue;

        TestFalse(TEXT("Built-in presets are read-only until copied"), Preset.EditableCopyId.IsValid());
        TestTrue(TEXT("Source and briefing are visible in the mission editor"), !Preset.Sources.IsEmpty() && !Preset.Briefing.IsEmpty());
        TestEqual(TEXT("Correct era"), Preset.Era.Id, FString(Case.Era));
        TestEqual(TEXT("Correct first faction"), Preset.Era.BlueFaction, FString(Case.Blue));
        TestEqual(TEXT("Correct second faction"), Preset.Era.OrangeFaction, FString(Case.Orange));
        TestTrue(TEXT("Deploys immediately from the historic scenario layout"), Preset.StartsInBattle());
        TestTrue(TEXT("Uses its own open terrain without a central crossing"),
            Preset.Terrain != battle::MarchTerrain::OpenField && battle::MarchCrossingsFor(Preset.Terrain).empty());

        Terrains.Add(Preset.Terrain);
        const auto Opening = MakeMissionOpening(Preset);
        const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
        TestEqual(TEXT("Deploys the authored regiments"), int32(Scenario.regiments.size()), Case.RegimentCount);
        auto World = battle::CreateWorld(Scenario, 42);
        if (TestTrue(TEXT("BattleCore accepts the scenario"), bool(World)))
        {
            const auto Navigation = MakeMissionNavigation(Scenario.obstacles, Preset.Field);
            bool bContact = false;
            for (int32 Tick = 0; Tick < 420 && !bContact; ++Tick)
            {
                const auto Frame = battle::Step(World.value, {}, {}, Navigation);
                if (!Frame)
                    break;
                for (const auto& Event : Frame.value.events)
                    bContact |= (Event.kind == battle::EventKind::Hit && !Event.projectile);
            }
            TestTrue(Item->Name + TEXT(" enters melee within 21 simulated seconds"), bContact);
        }

        Preset.Name += TEXT(" — проверка копии");
        FGuid Saved;
        FText Error;
        FMissionPreset Copy;
        if (TestTrue(TEXT("Can save a copy of the historical mission"),
                RegimentMissionPresets::SaveCopy(Folder.Path, Preset, Saved, Error)) &&
            TestTrue(TEXT("Can reopen its copy"), RegimentMissionPresets::Load(Folder.Path, Saved, Copy, Error)))
        {
            TestEqual(TEXT("The copy retains its terrain"), int32(Copy.Terrain), int32(Preset.Terrain));
            TestTrue(TEXT("The copy retains its sources"), Copy.Sources == Preset.Sources);
        }
    }
    TestEqual(TEXT("Each historic battlefield has a distinct terrain"), Terrains.Num(), 2);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionPresetFieldSizeTest, "RegimentBattle.MissionPresets.FieldSize",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionPresetFieldSizeTest::RunTest(const FString& Parameters)
{
    const FMissionPresetTestFolder Folder;
    const FGuid Id = FGuid::NewGuid();
    const TCHAR* Details = TEXT(",\"objective\":{\"goal\":\"Eliminate\",\"time_limit_seconds\":90,\"crossing\":1,\"required_regiments\":1,\"crossing_team\":0},\"briefing\":\"\",\"sources\":[],\"direct_deployment\":true");
    const auto FixtureWithField = [Details](const TCHAR* Width, const TCHAR* Height, const TCHAR* Coordinates)
    {
        const FString Regiments = FString(TEXT(",\"enabled\":true,\"group\":1")) + Coordinates;
        const FString Fields = FString::Printf(TEXT("%s,\"field\":{\"width_m\":%s,\"height_m\":%s}"), Details, Width, Height);
        return PresetFixture(2, *Regiments, *Fields);
    };

    FMissionPreset Loaded;
    FText Error;
    if (!TestTrue(TEXT("Writes a large field with larger coordinates"),
            Folder.WriteFixture(Id, *FixtureWithField(TEXT("240"), TEXT("160"), TEXT(",\"start_x\":95,\"start_y\":-61")))) ||
        !TestTrue(TEXT("Loads coordinates valid on a larger field"), RegimentMissionPresets::Load(Folder.Path, Id, Loaded, Error)))
        return false;
    TestEqual(TEXT("Loads field width"), Loaded.Field.width_m, 240);
    TestEqual(TEXT("Loads field depth"), Loaded.Field.height_m, 160);
    TestEqual(TEXT("Preserves the larger X coordinate"), Loaded.Roster[0].StartX.value_or(0.f), 95.f);
    TestEqual(TEXT("Preserves the larger Y coordinate"), Loaded.Roster[0].StartY.value_or(0.f), -61.f);

    FGuid CopyId;
    Loaded.Name = TEXT("Large field copy");
    if (!TestTrue(TEXT("Makes an editable copy"), RegimentMissionPresets::SaveCopy(Folder.Path, Loaded, CopyId, Error)) ||
        !TestTrue(TEXT("Reopens the copy"), RegimentMissionPresets::Load(Folder.Path, CopyId, Loaded, Error)))
        return false;
    TestEqual(TEXT("Round-trips field width"), Loaded.Field.width_m, 240);
    TestEqual(TEXT("Round-trips field depth"), Loaded.Field.height_m, 160);
    TestEqual(TEXT("Round-trips coordinates beyond the old field"),
        Loaded.Roster[0].StartX.value_or(0.f), 95.f);

    const FString InvalidFixtures[] = {
        FixtureWithField(TEXT("79"), TEXT("76"), TEXT("")),
        FixtureWithField(TEXT("120"), TEXT("701"), TEXT("")),
        FixtureWithField(TEXT("120.5"), TEXT("76"), TEXT("")),
        FixtureWithField(TEXT("80"), TEXT("60"), TEXT(",\"start_x\":37")),
        FixtureWithField(TEXT("80"), TEXT("60"), TEXT(",\"start_y\":27")),
    };
    for (const FString& Invalid : InvalidFixtures)
    {
        if (!TestTrue(TEXT("Writes an invalid field fixture"), Folder.WriteFixture(Id, *Invalid)))
            return false;
        TestFalse(TEXT("Rejects invalid dimensions or starts outside the resized field"),
            RegimentMissionPresets::Load(Folder.Path, Id, Loaded, Error));
        TestFalse(TEXT("Explains the invalid field"), Error.IsEmpty());
        TestEqual(TEXT("Leaves the loaded field intact"), Loaded.Field.width_m, 240);
    }

    FMissionPreset Compact = Loaded;
    Compact.Name = TEXT("Compact field with an inactive regiment");
    Compact.Field = {80, 60};
    for (int32 Index = 1; Index < MissionRegimentCount; ++Index)
    {
        Compact.Roster[Index].StartX.reset();
        Compact.Roster[Index].StartY.reset();
    }
    Compact.Roster[0].bEnabled = false;
    FGuid CompactId;
    if (!TestTrue(TEXT("A disabled regiment does not block downsizing"),
            RegimentMissionPresets::SaveCopy(Folder.Path, Compact, CompactId, Error)) ||
        !TestTrue(TEXT("Can reopen the downsized mission"), RegimentMissionPresets::Load(Folder.Path, CompactId, Compact, Error)))
        return false;
    TestEqual(TEXT("Disabled regiment retains its authored position"), Compact.Roster[0].StartX.value_or(0.f), 95.f);
    Compact.Roster[0].bEnabled = true;
    TestFalse(TEXT("Re-enabling requires moving the regiment onto the smaller field"), RegimentMissionPresets::Validate(Compact, Error));
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHillHoldPresetTest, "RegimentBattle.MissionPresets.HillHold",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHillHoldPresetTest::RunTest(const FString&)
{
    constexpr auto Goal = EMissionGoal::HillHold;
    const FGuid Builtin(0xA16D79C4, 0xB2474F66, 0x98D7143E, 0x622FCE91);
    FMissionPreset Preset;
    FText Error;
    if (!TestTrue(TEXT("Loads the built-in height exercise"), RegimentMissionPresets::LoadBuiltIn(Builtin, Preset)))
        return false;
    TestEqual(TEXT("The exercise uses the hill map"), Preset.Terrain, battle::MarchTerrain::Hill);
    TestEqual(TEXT("The exercise uses the hill objective"), Preset.Objective.Goal, Goal);
    TestEqual(TEXT("The exercise allows eight minutes"), Preset.Objective.TimeLimitSeconds, MissionDefaultTimeLimit);
    TestTrue(TEXT("The exercise starts from the authored deployment"), Preset.StartsInBattle());

    const FMissionPresetTestFolder Folder;
    FGuid Copy;
    Preset.Name = TEXT("Hill exercise fixture");
    if (!RegimentMissionPresets::SaveCopy(Folder.Path, Preset, Copy, Error))
    {
        AddError(FString::Printf(TEXT("The hill exercise can be saved: %s"), *Error.ToString()));
        return false;
    }
    FMissionPreset Loaded;
    if (!RegimentMissionPresets::Load(Folder.Path, Copy, Loaded, Error))
    {
        AddError(FString::Printf(TEXT("The hill copy can be reopened: %s"), *Error.ToString()));
        return false;
    }
    TestEqual(TEXT("Goal round trips"), Loaded.Objective.Goal, Preset.Objective.Goal);
    TestEqual(TEXT("Terrain round trips"), Loaded.Terrain, Preset.Terrain);
    TestEqual(TEXT("Deadline round trips"), Loaded.Objective.TimeLimitSeconds, Preset.Objective.TimeLimitSeconds);
    const auto Opening = MakeMissionOpening(Loaded.Roster, Loaded.Terrain, Loaded.Field);
    const auto Scenario = BuildPresetBattle(Loaded, Opening, EMissionDeployment::AuthoredStart);
    if (TestTrue(TEXT("Hill crest becomes an army objective"), Scenario.objective.has_value()))
    {
        const auto& Objective = *Scenario.objective;
        TestTrue(TEXT("Army objective is at the playable hill crest"),
            Scenario.hill && battle::OnHillCrest(*Scenario.hill, Objective.center) &&
            Objective.center.z == 0.f);
        TestEqual(TEXT("Orange defends the crest against the blue hold objective"), Objective.defending_team, 1);
        for (const auto& Mission : Scenario.command_setup->missions)
            TestTrue(TEXT("Army task uses the crest and radius"),
                Mission.intent.objective_position == Objective.center &&
                Mission.intent.objective_radius_m == Objective.radius_m);
    }
    Loaded.Terrain = battle::MarchTerrain::OpenField;
    TestFalse(TEXT("The hill goal requires the hill map"), RegimentMissionPresets::Validate(Loaded, Error));
    Loaded.Terrain = Preset.Terrain;
    Loaded.Objective.TimeLimitSeconds = 19;
    TestFalse(TEXT("A deadline shorter than the required hold is invalid"), RegimentMissionPresets::Validate(Loaded, Error));
    Loaded.Objective = {};
    TestTrue(TEXT("The hill terrain can be used with a different objective"), RegimentMissionPresets::Validate(Loaded, Error));
    return !HasAnyErrors();
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAncientSpecialistPresetTest, "RegimentBattle.MissionPresets.AncientSpecialists",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAncientSpecialistPresetTest::RunTest(const FString&)
{
    const FMissionPresetTestFolder Folder;
    const auto* Era = RegimentEraCatalog::Find(TEXT("ancient"));
    if (!TestNotNull(TEXT("The Ancient custom game is installed"), Era))
        return false;
    FMissionPreset Preset;
    RegimentMissionPresets::ApplyEra(Preset, *Era);
    Preset.Era.BlueFaction = TEXT("persia");
    Preset.Era.OrangeFaction = TEXT("carthage");
    Preset.Terrain = battle::MarchTerrain::OpenField;
    for (auto& Entry : Preset.Roster)
        Entry.bEnabled = false;

    using enum battle::BattlePlatform;
    const battle::BattlePlatform Expected[] = {IndianElephant, ScythedChariot, Catapult, Ballista, AfricanElephant};
    const int32 Slots[] = {1, 2, 3, 4, MissionRegimentsPerTeam + 1};
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Expected); ++Index)
    {
        auto& Entry = Preset.Roster[Slots[Index]];
        Entry.bEnabled = true;
        Entry.Platform = Expected[Index];
        Entry.PlatformCount = 2;
        Entry = Entry.Clamped();
    }
    FText Error;
    TestTrue(TEXT("A custom roster can use all five specialists"), RegimentMissionPresets::Validate(Preset, Error));

    Preset.Name = TEXT("Ancient specialist test copy");
    Preset.Roster[1].PlatformCount = 6;
    FGuid Copy;
    if (!TestTrue(TEXT("Saves a copy with specialist units"),
            RegimentMissionPresets::SaveCopy(Folder.Path, Preset, Copy, Error)))
        return false;
    FMissionPreset Loaded;
    if (!TestTrue(TEXT("Reloads the specialist copy"), RegimentMissionPresets::Load(Folder.Path, Copy, Loaded, Error)))
        return false;
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Expected); ++Index)
        TestTrue(TEXT("The custom copy preserves each chosen platform"), Loaded.Roster[Slots[Index]].Platform == Expected[Index]);
    TestEqual(TEXT("Keeps the platform count"), Loaded.Roster[1].PlatformCount, 6);
    TestEqual(TEXT("Keeps both support staff and platforms in the total"), Loaded.Roster[1].Total(), 9);
    TestEqual(TEXT("Artillery roster includes one commander and one musician"),
        Loaded.Roster[3].Total(), Loaded.Roster[3].PlatformCount + 2);

    Loaded.Roster[1].PlatformCount = 7;
    TestFalse(TEXT("Rejects an oversized platform detachment"), RegimentMissionPresets::Validate(Loaded, Error));
    Loaded.Roster[1].PlatformCount = 6;
    Loaded.Roster[1].Mounted = 5;
    TestFalse(TEXT("Rejects ordinary troops mixed into a platform detachment"),
        RegimentMissionPresets::Validate(Loaded, Error));
    Loaded.Roster[1].Mounted = 0;
    Loaded.Era.BlueFaction = TEXT("rome");
    TestFalse(TEXT("Rejects a platform unavailable to the faction"), RegimentMissionPresets::Validate(Loaded, Error));
    Loaded.Era.BlueFaction = TEXT("persia");

    for (auto& Entry : Loaded.Roster)
        if (Entry.Platform == None)
            Entry.bEnabled = false;
    Loaded.FigureTarget = MissionFigureCount(Loaded.Roster);
    TestTrue(TEXT("Platform-only armies can use their unscaled count"), RegimentMissionPresets::Validate(Loaded, Error));
    ++Loaded.FigureTarget;
    TestFalse(TEXT("Rejects scaling an army without ordinary troops"), RegimentMissionPresets::Validate(Loaded, Error));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHistoricalInfantryTest, "RegimentBattle.MissionPresets.HistoricalInfantry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHistoricalInfantryTest::RunTest(const FString& Parameters)
{
    using namespace battle;
    FMissionPreset Zama;
    if (!TestTrue(TEXT("Zama loads"), RegimentMissionPresets::LoadBuiltIn(
        FGuid(0x03BAE43F, 0x906A4969, 0xAD2D5FE8, 0x5C976925), Zama)))
        return false;
    const auto Opening = MakeMissionOpening(Zama);
    const std::array<SceneryCover, 1> Tree{{{{5.f, 3.f, 0.f}, .4f}}};
    const auto Scenario = BuildPresetBattle(Zama, Opening, EMissionDeployment::AuthoredStart, Tree);
    TestTrue(TEXT("Ancient infantry keeps its own skirmish rules"), Scenario.skirmisher_cover.empty());
    TestEqual(TEXT("Zama preserves its figure budget"), int32(Scenario.units.size()), Zama.FigureTarget);
    const auto World = CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("Starts Zama with historical troop profiles"), bool(World)))
        return false;
    const auto Legionary = std::ranges::find_if(Scenario.units, [](const UnitSpec& Unit)
    {
        return Unit.regiment == RegimentId{1} && Unit.ranged_attack.has_value();
    });
    if (TestTrue(TEXT("Legionaries carry a separate ranged attack"), Legionary != Scenario.units.end()))
    {
        TestFalse(TEXT("Pilum does not turn a legionary into an archer"), Legionary->archer);
        TestTrue(TEXT("Legionaries throw pila"), Legionary->ranged_weapon == RangedWeapon::Javelin);
        TestEqual(TEXT("Legionaries carry two pila"), Legionary->ammunition, 2u);
        TestTrue(TEXT("Melee and pilum have independent weapon stats"), Legionary->weapon.range < Legionary->ranged_attack->range);
    }
    const auto* Slingers = FindRegiment(World.value, RegimentId{9});
    if (TestNotNull(TEXT("A complete slinger regiment deploys"), Slingers))
    {
        TestTrue(TEXT("Slingers deploy in loose order"), Slingers->loose_skirmish);
        TestTrue(TEXT("A loose-order deployment reserves wider spaces"), Slingers->formation.spacing_m >= 1.8f);
        TestEqual(TEXT("The loose regiment has no additional detached screen"), Slingers->skirmisher_count, 0u);
        const auto MarchSlingers = std::ranges::find(Opening, Slingers->id, &MarchRegiment::id);
        if (TestTrue(TEXT("The marching representation includes the loose regiment"), MarchSlingers != Opening.end()))
        {
            TestEqual(TEXT("March and battle agree on the loose spacing"), MarchSlingers->formation.spacing_m,
                Slingers->formation.spacing_m);
            TestEqual(TEXT("March and battle agree on troop strength"), int32(MarchSlingers->figure_count),
                int32(Slingers->units.size()));
        }
    }
    TestTrue(TEXT("A separate regiment uses throwing javelins"), std::ranges::any_of(Scenario.units, [](const UnitSpec& Unit)
    {
        return Unit.regiment == RegimentId{10} && Unit.archer && Unit.ranged_weapon == RangedWeapon::Javelin;
    }));

    const FMissionPresetTestFolder Folder;
    FGuid Copy;
    FText Error;
    Zama.Name = TEXT("Зама · проверочная копия");
    if (!TestTrue(TEXT("Can save a historical formation as a custom copy"),
        RegimentMissionPresets::SaveCopy(Folder.Path, Zama, Copy, Error)))
    {
        AddError(Error.ToString());
        return false;
    }
    FMissionPreset Reloaded;
    if (!TestTrue(TEXT("Can reopen the copy"), RegimentMissionPresets::Load(Folder.Path, Copy, Reloaded, Error)))
    {
        AddError(Error.ToString());
        return false;
    }
    TestEqual(TEXT("Keeps the legionary profile"), Reloaded.Roster[0].InfantryProfile, FString(TEXT("legionaries")));
    TestEqual(TEXT("Keeps the loose slinger profile"), Reloaded.Roster[8].InfantryProfile, FString(TEXT("loose_sling")));
    Reloaded.Roster[0].InfantryProfile = TEXT("highlanders");
    TestFalse(TEXT("Rejects a profile outside its faction and era"), RegimentMissionPresets::Validate(Reloaded, Error));

    FMissionPreset Waterloo;
    if (!TestTrue(TEXT("Waterloo loads"), RegimentMissionPresets::LoadBuiltIn(
        FGuid(0x7E801C0A, 0x1E9941BD, 0x983E0DFE, 0x4DC07B33), Waterloo)))
        return false;
    TestEqual(TEXT("Waterloo has a Highland regiment"), Waterloo.Roster[8].InfantryProfile, FString(TEXT("highlanders")));
    auto& Highlanders = Waterloo.Roster[8];
    Highlanders.Swords += Highlanders.Archers;
    Highlanders.Archers = 0;
    Highlanders.FormationFiles = 0;
    const auto WaterlooOpening = MakeMissionOpening(Waterloo);
    const auto WaterlooScenario = BuildPresetBattle(Waterloo, WaterlooOpening, EMissionDeployment::AuthoredStart, Tree);
    TestEqual(TEXT("Napoleonic battle receives the displayed cover"), int32(WaterlooScenario.skirmisher_cover.size()), 1);
    bool HasLightScreen = false;
    for (const auto& Regiment : WaterlooScenario.regiments)
        if (Waterloo.Roster[int32(Regiment.id.value - 1)].InfantryProfile == TEXT("british_light"))
            HasLightScreen |= Regiment.skirmisher_count > 0;
    TestTrue(TEXT("British light companies can send skirmishers out"), HasLightScreen);
    TestEqual(TEXT("Waterloo preserves its figure budget"), int32(WaterlooScenario.units.size()), Waterloo.FigureTarget);
    TestTrue(TEXT("Highlanders use muskets"), std::ranges::any_of(WaterlooScenario.units, [](const UnitSpec& Unit)
    {
        return Unit.regiment == RegimentId{9} && Unit.archer && Unit.ranged_weapon == RangedWeapon::Musket;
    }));
    const auto HighlanderFormation = std::ranges::find(WaterlooScenario.regiments, RegimentId{9}, &RegimentSpec::id);
    if (TestTrue(TEXT("The Highlanders deploy"), HighlanderFormation != WaterlooScenario.regiments.end()))
    {
        const auto MarchHighlanders = std::ranges::find(WaterlooOpening, RegimentId{9}, &MarchRegiment::id);
        if (TestTrue(TEXT("The Highlander figure count is available"), MarchHighlanders != WaterlooOpening.end()))
            TestEqual(TEXT("The named musket profile selects a firing line despite the legacy counts"),
                HighlanderFormation->formation.columns,
                LinearInfantryFormation(HighlanderFormation->formation, MarchHighlanders->figure_count, true).columns);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExpandedBattalionPresetTest, "RegimentBattle.MissionPresets.ExpandedBattalions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExpandedBattalionPresetTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!TestTrue(TEXT("Loads the expanded Waterloo scenario"), RegimentMissionPresets::LoadBuiltIn(
        FGuid(0x7E801C0A, 0x1E9941BD, 0x983E0DFE, 0x4DC07B33), Preset)))
        return false;
    TestTrue(TEXT("The enlarged map reserves space beyond the original field"),
        Preset.Field.width_m * Preset.Field.height_m >= 560 * 380 * 19 / 10);
    const auto Opening = MakeMissionOpening(Preset);
    const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
    TestEqual(TEXT("Waterloo has 36 independent battalions and batteries"), int32(Scenario.regiments.size()), 36);
    TestEqual(TEXT("Waterloo deploys 7,500 figures"), int32(Scenario.units.size()), 7500);
    const auto World = battle::CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("The expanded command tree is valid"), bool(World)))
        return false;
    for (int32 Team = 0; Team < 2; ++Team)
    {
        const auto LastBattalion = battle::RegimentId{uint64(MissionRosterIndex(Team, 17) + 1)};
        const auto* Found = battle::FindRegiment(World.value, LastBattalion);
        if (TestNotNull(TEXT("The last battalion is present"), Found))
            TestEqual(TEXT("Expanded battalions retain the correct team"), Found->team, Team);
    }
    const auto Navigation = MakeMissionNavigation(Scenario.obstacles, Preset.Field);
    const float OpenWing = Preset.Field.HalfHeight() - 20.f;
    const battle::Pose MarchStart{{-80.f, OpenWing, 0.f}, 0.f};
    TestTrue(TEXT("The larger playable flank has a path"),
        Navigation.FindPath({MarchStart, {80.f, OpenWing, 0.f}, {6.f, 5.f}}).status == battle::Status::Ok);

    const FMissionPresetTestFolder Folder;
    FGuid Copy;
    FText Error;
    Preset.Name = TEXT("Expanded Waterloo copy");
    if (!TestTrue(TEXT("Saves all thirty-six slots"), RegimentMissionPresets::SaveCopy(Folder.Path, Preset, Copy, Error)) ||
        !TestTrue(TEXT("Loads the expanded copy"), RegimentMissionPresets::Load(Folder.Path, Copy, Preset, Error)))
    {
        AddError(Error.ToString());
        return false;
    }
    TestEqual(TEXT("Records all three roster blocks"), MissionRosterExtent(Preset.Roster), 36);
    const int32 ExtraSlot = MissionRosterIndex(1, 17);
    const auto ExtraStart = Preset.Roster[ExtraSlot].StartX;
    for (int32 Slot = MissionRegimentCount; Slot < MissionRosterCapacity; ++Slot)
        Preset.Roster[Slot].bEnabled = false;
    if (TestTrue(TEXT("Can suspend all extra battalions"), RegimentMissionPresets::Save(Folder.Path, Copy, Preset, Error)) &&
        TestTrue(TEXT("Can reopen suspended extra battalions"), RegimentMissionPresets::Load(Folder.Path, Copy, Preset, Error)))
    {
        TestEqual(TEXT("Suspended extra battalions stay disabled"), MissionRosterExtent(Preset.Roster), MissionRegimentCount);
        TestTrue(TEXT("Suspended battalions keep their authored positions"),
            ExtraStart && Preset.Roster[ExtraSlot].StartX == ExtraStart);
    }
    return !HasAnyErrors();
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentDaykanRosterTest, "RegimentBattle.MissionPresets.DaykanRoster",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentDaykanRosterTest::RunTest(const FString&)
{
    const FMissionPresetTestFolder Folder;
    FMissionPreset Preset, Source, Saved;
    FGuid Copy;
    FText Error;
    const auto Directory = FPaths::ProjectContentDir() / TEXT("Battle/HistoricalPresets");
    if (!TestTrue(TEXT("Daykan loads as both source and playable battle"),
            RegimentMissionPresets::Load(Directory, MissionDaykanId, Source, Error) &&
            RegimentMissionPresets::LoadBuiltIn(MissionDaykanId, Preset)))
        return false;
    Preset.Name = TEXT("Daykan assault roster copy");
    if (!TestTrue(TEXT("The extended assault roster survives a save and reload"),
            RegimentMissionPresets::SaveCopy(Folder.Path, Preset, Copy, Error) &&
            RegimentMissionPresets::Load(Folder.Path, Copy, Saved, Error)))
    {
        AddError(Error.ToString());
        return false;
    }
    TestEqual(TEXT("Daykan keeps its original deployment budget"), Preset.FigureTarget, Source.FigureTarget);
    for (int32 Slot = 0; Slot < 24; ++Slot)
    {
        const auto& Original = Source.Roster[MissionRosterIndex(1, Slot)];
        const auto& First = Saved.Roster[MissionRosterIndex(1, Slot)];
        const auto& Second = Saved.Roster[MissionRosterIndex(1, Slot + 24)];
        TestTrue(TEXT("Each pair keeps its original lane, role and full strength"),
            First.bEnabled && Second.bEnabled && First.Group == Original.Group && Second.Group == Original.Group &&
            First.InfantryProfile == Original.InfantryProfile && Second.InfantryProfile == Original.InfantryProfile &&
            First.Swords + Second.Swords == Original.Swords && First.Spearmen + Second.Spearmen == Original.Spearmen &&
            First.Archers + Second.Archers == Original.Archers && FMath::Abs(First.Total() - Second.Total()) <= 1);
    }
    for (int32 Slot : {48, 49})
    {
        const auto& Entry = Saved.Roster[MissionRosterIndex(1, Slot)];
        TestTrue(TEXT("Each captured battery survives in the final save block"),
            Entry.bEnabled && Entry.Platform == battle::BattlePlatform::Catapult && Entry.PlatformCount == 1);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMissionShooterSpecializationTest,
    "RegimentBattle.MissionPresets.ShooterSpecialization",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMissionShooterSpecializationTest::RunTest(const FString&)
{
    const FMissionPresetTestFolder Folder;
    FMissionPreset Original;
    Original.Name = TEXT("Стрелковый полк");
    Original.Terrain = battle::MarchTerrain::OpenField;
    Original.Roster[0] = {0, MissionMaxSpecialists};
    Original.Roster[1] = {30, 28, 20};
    TestEqual(TEXT("A dedicated shooter unit can use all the infantry slots"),
        Original.Roster[0].Clamped().Archers, MissionMaxSpecialists);
    TestEqual(TEXT("The combined infantry limit is respected even while editing"),
        FMissionRosterEntry(MissionMaxSwords, MissionMaxSpecialists).Total(), MissionMaxRegiment);

    FMissionPreset Loaded;
    FGuid CopyId;
    FText Error;
    if (TestTrue(TEXT("Authoring accepts specialist and mixed formations"),
        RegimentMissionPresets::SaveCopy(Folder.Path, Original, CopyId, Error)) &&
        TestTrue(TEXT("The new preset loads again"),
            RegimentMissionPresets::Load(Folder.Path, CopyId, Loaded, Error)))
    {
        TestEqual(TEXT("Keeps all archers in the specialized regiment"), Loaded.Roster[0].Archers, MissionMaxSpecialists);
        TestTrue(TEXT("The player can still author a mixed regiment"),
            Loaded.Roster[1].Swords == Original.Roster[1].Swords &&
            Loaded.Roster[1].Archers == Original.Roster[1].Archers &&
            Loaded.Roster[1].Spearmen == Original.Roster[1].Spearmen);
    }

    int32 Foot = 0, Specialist = 0, Ranged = 0;
    for (const auto& Item : RegimentMissionPresets::BuiltIns())
    {
        if (!Item.bHistorical)
            continue;
        FMissionPreset Preset;
        if (!TestTrue(TEXT("Historical preset loads"), RegimentMissionPresets::LoadBuiltIn(Item.Id, Preset)))
            continue;
        for (const auto& Entry : Preset.Roster)
        {
            if (!Entry.bEnabled || Entry.bCavalry || Entry.Platform != battle::BattlePlatform::None ||
                !Entry.InfantryProfile.IsEmpty())
                continue;
            ++Foot;
            const int32 Roles = int32(Entry.Swords > 0) + int32(Entry.Archers > 0) + int32(Entry.Spearmen > 0);
            Specialist += Roles == 1;
            Ranged += Roles == 1 && Entry.Archers > 0;
        }
    }
    TestTrue(TEXT("At least two thirds of unprofiled historical infantry regiments specialize"),
        Foot > 0 && Specialist * 3 >= Foot * 2);
    TestTrue(TEXT("The campaign library contains dedicated shooter regiments"), Ranged >= 35);
    return !HasAnyErrors();
}

#endif
