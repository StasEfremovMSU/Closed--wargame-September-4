#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "RegimentBattlePlayback.h"
#include "RegimentMissionProgress.h"
#include "RegimentMissionScenario.h"
#if WITH_EDITOR
#include "Misc/Paths.h"
#include "RegimentMissionAuthoring.h"
#endif

THIRD_PARTY_INCLUDES_START
#include "battle/Formation.h"
THIRD_PARTY_INCLUDES_END

namespace
{
const FGuid CannaeId(0xBD8E7423, 0xCDA541E0, 0xAD6DAF78, 0xD4C9F547);
const FGuid WaterlooId(0x7E801C0A, 0x1E9941BD, 0x983E0DFE, 0x4DC07B33);
const FGuid BorodinoId(0x36FE71C7, 0x5AFD565A, 0xBB6E7B4A, 0x60281750);

battle::Result<battle::World> MakeHistoricalWorld(const FMissionPreset& Preset)
{
    const auto Opening = MakeMissionOpening(Preset.Roster, Preset.Terrain, Preset.Field, Preset.FigureTarget);
    return battle::CreateWorld(BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart), 42);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentCannaeBenchmarkTest, "RegimentBattle.HistoricalBenchmark.Cannae",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentCannaeBenchmarkTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!TestTrue(TEXT("Cannae loads from the historical catalogue"),
        RegimentMissionPresets::LoadBuiltIn(CannaeId, Preset)))
        return false;

    auto Created = MakeHistoricalWorld(Preset);
    if (!TestTrue(TEXT("The actual deployment creates a world"), bool(Created)))
        return false;

    auto& World = Created.value;
    TestTrue(TEXT("The tactical world has a breakthrough marker"), World.scenario.objective.has_value());
    FRegimentMissionProgress Mission(Preset, World);
    const auto Deadline = battle::Tick(Preset.Objective.TimeLimitSeconds) * FRegimentBattlePlayback::StepsPerSecond;

    World.tick = Deadline - 1;
    Mission.Update(World);
    TestTrue(TEXT("The benchmark is still running before time expires"), World.outcome == battle::BattleOutcome::Running);

    World.tick = Deadline;
    Mission.Update(World);
    TestTrue(TEXT("Failing to reach the breakthrough area makes Carthage win at the deadline"),
        World.outcome == battle::BattleOutcome::Victory && World.winner_team == 1);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAuthoringDiagnosticTest, "RegimentBattle.HistoricalBenchmark.Diagnostics",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAuthoringDiagnosticTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    FText Error;
    Preset.Roster[8].Group = 6;
    TestFalse(TEXT("Rejects a group outside the command hierarchy"), RegimentMissionPresets::Validate(Preset, Error));
    TestTrue(TEXT("Diagnostic identifies the exact authored field"), Error.ToString().Contains(TEXT("regiments[8].group")));

    Preset.Roster[8].Group = 0;
    Preset.Roster[8].StartY = 100.f;
    TestFalse(TEXT("Rejects a coordinate beyond the current field"), RegimentMissionPresets::Validate(Preset, Error));
    TestTrue(TEXT("Coordinate diagnostic identifies its axis and slot"), Error.ToString().Contains(TEXT("regiments[8].start_y")));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentCannaeFormationTest, "RegimentBattle.HistoricalBenchmark.CannaeFormation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentCannaeFormationTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!TestTrue(TEXT("Cannae loads"), RegimentMissionPresets::LoadBuiltIn(CannaeId, Preset)))
        return false;
    auto Created = MakeHistoricalWorld(Preset);
    if (!TestTrue(TEXT("Cannae deploys at intended scale"), bool(Created)))
        return false;

    auto& World = Created.value;
    auto* Lead = battle::FindRegiment(World, {1});
    auto* Second = battle::FindRegiment(World, {2});
    auto* Horse = battle::FindRegiment(World, {4});
    const auto* Center = battle::FindRegiment(World, {7});
    const auto* Wing = battle::FindRegiment(World, {9});
    if (!Lead || !Second || !Horse || !Center || !Wing || !World.scenario.objective)
    {
        AddError(TEXT("The scenario needs its five main formations and a tactical objective."));
        return false;
    }
    const auto Footprint = battle::Footprint(*Lead);
    TestTrue(TEXT("The Roman lead deploys in line with more depth than the Carthaginian center"),
        Footprint.width_m > Footprint.depth_m && Footprint.depth_m > battle::Footprint(*Center).depth_m);
    TestTrue(TEXT("The Carthaginian center is forward of the infantry wing"),
        Center->pose.position.x + 22.f < Wing->pose.position.x);
    TestTrue(TEXT("The Roman cavalry occupies a separate flank lane"),
        FMath::Abs(Horse->pose.position.y - Lead->pose.position.y) > 50.f);
    TestEqual(TEXT("Keeps the expanded Cannae figure budget"), int32(World.units.size()), 7500);

    const auto Enter = [&World](battle::RegimentState& Regiment, float LateralOffset)
    {
        const auto Destination = World.scenario.objective->center + battle::Vec3{0.f, LateralOffset, 0.f};
        const auto Delta = Destination - Regiment.pose.position;
        Regiment.pose.position = Destination;
        for (const auto Id : Regiment.units)
            if (auto* Fighter = battle::FindUnit(World, Id))
                Fighter->pose.position = Fighter->pose.position + Delta;
    };

    FRegimentMissionProgress Progress(Preset, World);
    Enter(*Lead, -12.f);
    Enter(*Horse, 35.f);
    ++World.tick;
    Progress.Update(World);
    TestTrue(TEXT("One center regiment and flank cavalry do not complete the assigned breach"),
        World.outcome == battle::BattleOutcome::Running);
    Enter(*Second, 12.f);
    Second->panic = true;
    ++World.tick;
    Progress.Update(World);
    TestTrue(TEXT("A routed center formation cannot count toward the objective"),
        World.outcome == battle::BattleOutcome::Running);
    Second->panic = false;
    ++World.tick;
    Progress.Update(World);
    TestTrue(TEXT("Two formed Roman center regiments through the zone win"),
        World.outcome == battle::BattleOutcome::Victory && World.winner_team == 0);

    int32 Eligible = 0;
    for (int32 Index = 0; Index < MissionRosterCapacity; ++Index)
        if (IsMissionBreakthroughInfantry(Index, Preset.Roster[Index], Preset.Objective.Breakthrough->Group))
            ++Eligible;
    Preset.Objective.RequiredRegiments = Eligible + 1;
    FText Error;
    TestFalse(TEXT("Reject impossible breakthrough count"), RegimentMissionPresets::Validate(Preset, Error));
    TestTrue(TEXT("The error names the breakthrough count field"),
        Error.ToString().Contains(TEXT("objective.required_regiments")));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentWaterlooBenchmarkTest, "RegimentBattle.HistoricalBenchmark.Waterloo",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentWaterlooBenchmarkTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!TestTrue(TEXT("Waterloo loads"), RegimentMissionPresets::LoadBuiltIn(WaterlooId, Preset)))
        return false;
    auto Created = MakeHistoricalWorld(Preset);
    if (!TestTrue(TEXT("Waterloo deploys"), bool(Created)))
        return false;
    auto& World = Created.value;
    auto* Assault = battle::FindRegiment(World, {1});
    auto* Defender = battle::FindRegiment(World, {7});
    const auto* SupportingLine = battle::FindRegiment(World, {2});
    if (!Assault || !Defender || !SupportingLine || !World.scenario.hill)
    {
        AddError(TEXT("Expected the French column, firing line, British defenders and the ridge."));
        return false;
    }
    TestTrue(TEXT("French center attacks in column and its flank supports in line"),
        !battle::IsLinearFiringLine(*Assault) && battle::IsLinearFiringLine(*SupportingLine));
    TestTrue(TEXT("British front is a firing line"), battle::IsLinearFiringLine(*Defender));
    const auto Crest = battle::HillObjectiveCrest(*World.scenario.hill);
    if (!TestTrue(TEXT("Waterloo has a playable objective crest"), bool(Crest)))
        return false;

    const auto MoveTo = [&World](battle::RegimentState& Regiment, battle::Vec3 Point)
    {
        const auto Delta = Point - Regiment.pose.position;
        Regiment.pose.position = Point;
        for (const auto Id : Regiment.units)
            if (auto* Fighter = battle::FindUnit(World, Id))
                Fighter->pose.position = Fighter->pose.position + Delta;
    };
    const auto PlaceOnCrest = [&](battle::RegimentState& Regiment)
    {
        MoveTo(Regiment, {Crest->center.x, Crest->center.y, 0.f});
    };

    FRegimentMissionProgress Progress(Preset, World);
    PlaceOnCrest(*Assault);
    PlaceOnCrest(*Defender);
    const auto Hold = MissionHillHoldSeconds * FRegimentBattlePlayback::StepsPerSecond;
    for (int32 Sample = 0; Sample < Hold; ++Sample)
    {
        ++World.tick;
        Progress.Update(World);
    }
    TestTrue(TEXT("A French charge onto a still-defended ridge cannot win"),
        World.outcome == battle::BattleOutcome::Running);

    for (auto& Regiment : World.regiments)
        if (Regiment.team == 1)
            MoveTo(Regiment, {Preset.Field.HalfWidth() - 20.f, 0.f, 0.f});
    for (int32 Sample = 0; Sample < Hold; ++Sample)
    {
        ++World.tick;
        Progress.Update(World);
    }
    TestTrue(TEXT("Forcing the defenders off and holding the crest wins"),
        World.outcome == battle::BattleOutcome::Victory && World.winner_team == 0);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHistoricalRangedGapClosureTest, "RegimentBattle.HistoricalBenchmark.RangedGapClosure",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHistoricalRangedGapClosureTest::RunTest(const FString&)
{
    const struct
    {
        FGuid Id;
        const TCHAR* Name;
    } Battles[]{{WaterlooId, TEXT("Waterloo")}, {BorodinoId, TEXT("Borodino")}};

    for (const auto& Battle : Battles)
    {
        FMissionPreset Preset;
        if (!TestTrue(FString::Printf(TEXT("%s loads from the historical catalogue"), Battle.Name),
            RegimentMissionPresets::LoadBuiltIn(Battle.Id, Preset)))
            continue;

        const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
        TestTrue(FString::Printf(TEXT("%s applies the Napoleonic era rules"), Battle.Name), Scenario.rules.linear_infantry);
        TestTrue(FString::Printf(TEXT("%s closes gaps after ranged casualties"), Battle.Name),
            Scenario.rules.close_ranged_casualty_gaps);

        Preset.bRegimentTactics = false;
        const auto TacticsOff = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
        TestFalse(FString::Printf(TEXT("%s leaves ranged casualty gaps open with tactics disabled"), Battle.Name),
            TacticsOff.rules.close_ranged_casualty_gaps);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentBorodinoRedoubtTest, "RegimentBattle.HistoricalBenchmark.BorodinoRedoubt",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentBorodinoRedoubtTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    if (!TestTrue(TEXT("Borodino loads"), RegimentMissionPresets::LoadBuiltIn(BorodinoId, Preset)))
        return false;
    auto Created = MakeHistoricalWorld(Preset);
    if (!TestTrue(TEXT("Borodino deploys"), bool(Created)))
        return false;
    const auto& World = Created.value;
    const auto* Battery = battle::FindRegiment(World, {10});
    const auto Inside = std::ranges::find_if(World.scenario.obstacles, [](const auto& Area)
    {
        return Area.feature == battle::TerrainFeature::RedoubtInterior && Area.min_y < 0.f && Area.max_y > 0.f;
    });
    if (!TestTrue(TEXT("Raevsky's battery and the central redoubt exist"),
        Battery && Inside != World.scenario.obstacles.end()))
        return false;
    int32 RussianGuns = 0;
    TSet<uint64> RussianGunCompanies;
    TSet<const battle::Obstacle*> OccupiedWorks;
    for (const auto& Unit : World.units)
        if (Unit.platform == battle::BattlePlatform::FieldGun && battle::UnitTeam(World, Unit) == Battery->team)
        {
            ++RussianGuns;
            RussianGunCompanies.Add(Unit.regiment.value);
            const auto* Company = battle::FindRegiment(World, Unit.regiment);
            if (!TestNotNull(TEXT("Each cannon belongs to a deployed company"), Company))
                continue;
            const auto* Work = battle::RedoubtInteriorAt(World.scenario.obstacles, Company->pose.position);
            if (!TestNotNull(TEXT("Each gun company starts inside a redoubt"), Work))
                continue;
            OccupiedWorks.Add(Work);
            const auto Size = battle::Footprint(*Company);
            const auto Front = battle::Forward(Company->pose.yaw) * (.5f * Size.depth_m);
            const auto Flank = battle::Right(Company->pose.yaw) * (.5f * Size.width_m);
            for (float Rank : {-1.f, 1.f})
                for (float File : {-1.f, 1.f})
                    TestTrue(TEXT("The complete deployed gun frontage fits inside its earthwork"),
                        battle::RedoubtInteriorAt(World.scenario.obstacles,
                            Company->pose.position + Front * Rank + Flank * File) == Work);
            TestTrue(TEXT("Each cannon starts inside its own company's earthwork"),
                battle::RedoubtInteriorAt(World.scenario.obstacles, Unit.pose.position) == Work);
            TestTrue(TEXT("Raevsky's battery has heavy 12-pounder guns"),
                Unit.field_gun_class == battle::FieldGunClass::Heavy);
            TestTrue(TEXT("Gun positions are aligned along the frontage"),
                FMath::IsNearlyEqual(Unit.pose.position.x, Company->pose.position.x, .002f));
            const auto Forward = battle::Forward(Unit.pose.yaw);
            TestTrue(TEXT("The gun starts facing the French approach"),
                Forward.x < -.9f);
            TestFalse(TEXT("Every gun has a clear firing lane through its parapet"),
                battle::EvaluateTerrainShot(Unit.pose.position, Unit.pose.position + Forward * 36.f,
                    World.scenario.obstacles).blocked);
        }
    TestEqual(TEXT("The main battery and two side works field three guns apiece"), RussianGuns, 9);
    TestEqual(TEXT("Three separate Russian gun companies deploy"), RussianGunCompanies.Num(), 3);
    TestEqual(TEXT("The three gun companies occupy separate earthworks"), OccupiedWorks.Num(), 3);
    int32 FrenchLightGuns = 0;
    int32 FrenchHeavyGuns = 0;
    TSet<uint64> FrenchGunRegiments;
    for (const auto& Unit : World.units)
        if (Unit.platform == battle::BattlePlatform::FieldGun && battle::UnitTeam(World, Unit) != Battery->team)
        {
            ++(Unit.field_gun_class == battle::FieldGunClass::Light ? FrenchLightGuns : FrenchHeavyGuns);
            FrenchGunRegiments.Add(Unit.regiment.value);
        }
    TestEqual(TEXT("The French forward battery deploys two light guns"), FrenchLightGuns, 2);
    TestEqual(TEXT("The French rear battery retains two heavy guns"), FrenchHeavyGuns, 2);

    int32 SupportingBattalions = 0;
    int32 Skirmishers = 0;
    TSet<const battle::Obstacle*> GarrisonedSideWorks;
    for (const auto& Regiment : World.regiments)
    {
        const auto Slot = int32(Regiment.id.value - 1);
        if (Regiment.team != Battery->team || Slot >= MissionRosterCapacity)
            continue;
        const auto& Profile = Preset.Roster[Slot].InfantryProfile;
        if (Profile == TEXT("russian_jaegers_skirmish"))
        {
            ++Skirmishers;
            TestTrue(TEXT("The jaeger screens deploy in loose order on the forward flanks"),
                Regiment.loose_skirmish && Regiment.pose.position.x < 0.f &&
                FMath::Abs(Regiment.pose.position.y) > 40.f &&
                !battle::RedoubtInteriorAt(World.scenario.obstacles, Regiment.pose.position));
        }
        else if (Profile == TEXT("russian_line") || Profile == TEXT("russian_grenadiers"))
        {
            const auto* Work = battle::RedoubtInteriorAt(World.scenario.obstacles, Regiment.pose.position);
            const auto Size = battle::Footprint(Regiment);
            if (Work && Work != &*Inside)
            {
                TestTrue(TEXT("The side work contains the full infantry formation"),
                    Regiment.pose.position.x - .5f * Size.depth_m >= Work->min_x &&
                    Regiment.pose.position.x + .5f * Size.depth_m <= Work->max_x &&
                    Regiment.pose.position.y - .5f * Size.width_m >= Work->min_y &&
                    Regiment.pose.position.y + .5f * Size.width_m <= Work->max_y);
                GarrisonedSideWorks.Add(Work);
                continue;
            }
            ++SupportingBattalions;
            TestTrue(TEXT("The supporting battalions form a wide line just behind the main redoubt"),
                Regiment.pose.position.x - .5f * Size.depth_m > Inside->max_x &&
                Regiment.pose.position.x < Inside->max_x + 24.f && Size.width_m > 2.f * Size.depth_m);
        }
    }
    TestEqual(TEXT("Both side works have infantry garrisons"), GarrisonedSideWorks.Num(), 2);
    TestEqual(TEXT("Four jaeger screens deploy"), Skirmishers, 4);
    TestEqual(TEXT("Eight Russian battalions form the supporting line"), SupportingBattalions, 8);

    const auto* Center = battle::FindRegiment(World, {1});
    const auto* North = battle::FindRegiment(World, {2});
    const auto* South = battle::FindRegiment(World, {3});
    if (!TestTrue(TEXT("The French opening has three infantry commands"), Center && North && South))
        return false;
    TestTrue(TEXT("French infantry starts on three distinct approaches"),
        Center->pose.position.x <= -160.f &&
        Center->pose.position.y > Inside->min_y && Center->pose.position.y < Inside->max_y &&
        North->pose.position.y < Inside->min_y && South->pose.position.y > Inside->max_y);

    float WesternmostInfantry = TNumericLimits<float>::Max();
    float EasternmostGun = -TNumericLimits<float>::Max();
    float ClosestMusketMargin = TNumericLimits<float>::Max();
    for (const auto& Unit : World.units)
    {
        if (Unit.regiment.value == 0 || battle::UnitTeam(World, Unit) == Battery->team)
            continue;
        if (Unit.platform == battle::BattlePlatform::FieldGun)
            EasternmostGun = FMath::Max(EasternmostGun, Unit.pose.position.x);
        if (Unit.platform == battle::BattlePlatform::None && Unit.troop != battle::UnitTroop::Mounted &&
            !FrenchGunRegiments.Contains(Unit.regiment.value))
            WesternmostInfantry = FMath::Min(WesternmostInfantry, Unit.pose.position.x);
        for (const auto& Defender : World.units)
        {
            if (Defender.ranged_weapon != battle::RangedWeapon::Musket ||
                battle::UnitTeam(World, Defender) != Battery->team)
                continue;
            const auto Delta = Unit.pose.position - Defender.pose.position;
            const float Distance = FMath::Sqrt(Delta.x * Delta.x + Delta.y * Delta.y);
            const float Range = Unit.ranged_weapon == battle::RangedWeapon::Musket
                ? FMath::Max(Unit.weapon.range, Defender.weapon.range) : Defender.weapon.range;
            ClosestMusketMargin = FMath::Min(ClosestMusketMargin, Distance - Range);
        }
    }
    TestTrue(TEXT("All French guns start behind the rear edge of the infantry"),
        EasternmostGun < WesternmostInfantry);
    TestTrue(TEXT("The whole French opening is outside musket range at the actual soldier positions"),
        ClosestMusketMargin > 5.f && ClosestMusketMargin < 200.f);
    return !HasAnyErrors();
}

#if WITH_EDITOR

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHistoricalFrontageTest, "RegimentBattle.HistoricalBenchmark.Frontage",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHistoricalFrontageTest::RunTest(const FString&)
{
    const struct { FGuid Id; float MinimumFrontage; } Cases[] = {
        {CannaeId, 240.f},
        {FGuid(0x6DC62DF8, 0x9CFA521A, 0xB4829690, 0x956C5B22), 370.f},
    };
    for (const auto& Case : Cases)
    {
        FMissionPreset Preset;
        if (!TestTrue(TEXT("The widened historical battle loads"), RegimentMissionPresets::LoadBuiltIn(Case.Id, Preset)))
            continue;
        FText Error;
        const auto Preview = BuildMissionAuthoringPreview(Preset, Error);
        const auto Created = battle::CreateWorld(
            BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart), 42);
        if (!TestTrue(Preset.Name + TEXT(" has both a tactical preview and a deployed battle"),
                Preview.IsSet() && bool(Created)))
            continue;

        float South[2] = {TNumericLimits<float>::Max(), TNumericLimits<float>::Max()};
        float North[2] = {-TNumericLimits<float>::Max(), -TNumericLimits<float>::Max()};
        for (const auto& Spawn : Preview->Spawns)
        {
            const auto* Regiment = battle::FindRegiment(Created.value, {uint64(Spawn.Slot + 1)});
            if (!TestNotNull(TEXT("The previewed company deploys"), Regiment))
                continue;
            const auto Size = battle::Footprint(*Regiment);
            TestTrue(TEXT("The preview displays the deployed tactical position and frontage"),
                battle::Distance(Spawn.Actual.position, Regiment->pose.position) < .01f &&
                FMath::IsNearlyEqual(Spawn.Size.width_m, Size.width_m, .01f));
            const auto& Entry = Preset.Roster[Spawn.Slot];
            if (!Entry.bCavalry && Entry.Platform == battle::BattlePlatform::None)
                TestTrue(FString::Printf(TEXT("%s infantry %d deploys in line"), *Preset.Name, Spawn.Slot + 1),
                    Size.width_m > Size.depth_m);
            const int32 Team = Regiment->team;
            South[Team] = FMath::Min(South[Team], Regiment->pose.position.y - .5f * Size.width_m);
            North[Team] = FMath::Max(North[Team], Regiment->pose.position.y + .5f * Size.width_m);
        }
        for (int32 Team : {0, 1})
            TestTrue(Preset.Name + TEXT(" deploys each army across the widened front"),
                North[Team] - South[Team] >= Case.MinimumFrontage);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHistoricalStrengthTest, "RegimentBattle.HistoricalBenchmark.Strength",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHistoricalStrengthTest::RunTest(const FString&)
{
    const struct { FGuid Id; int32 FigureTotal; } Cases[] = {
        {FGuid(0xB60CD12C, 0xBABE4FF6, 0x894C48EC, 0xB4F96421), 4700},
        {FGuid(0x99B894D5, 0xBDAE4DEC, 0x91627D84, 0xD24FE7C9), 4400},
    };
    for (const auto& Case : Cases)
    {
        FMissionPreset Preset;
        if (!TestTrue(TEXT("The historical roster loads"), RegimentMissionPresets::LoadBuiltIn(Case.Id, Preset)))
            continue;
        auto Created = MakeHistoricalWorld(Preset);
        if (!TestTrue(Preset.Name + TEXT(" deploys its entire roster"), bool(Created)))
            continue;
        auto& World = Created.value;
        TestEqual(Preset.Name + TEXT(" preserves the authored figure budget"), int32(World.units.size()), Case.FigureTotal);
        int32 Figures[2]{};
        int32 Guns[2]{};
        for (const auto& Unit : World.units)
        {
            const auto Team = battle::UnitTeam(World, Unit);
            if (Team < 0 || Team > 1)
                continue;
            ++Figures[Team];
            Guns[Team] += Unit.platform == battle::BattlePlatform::FieldGun;
        }
        if (Preset.Terrain == battle::MarchTerrain::Crecy)
        {
            TestTrue(TEXT("The French field roughly twice as many figures as the English"),
                Figures[0] * 100 >= 185 * Figures[1] && Figures[0] * 100 <= 215 * Figures[1]);
            for (const auto& Regiment : World.regiments)
                if (Regiment.team == 1)
                    TestFalse(TEXT("The English ridge troops fight on foot"), Preset.Roster[Regiment.id.value - 1].bCavalry);
        }
        else
        {
            TestEqual(TEXT("Marengo deploys six French guns"), Guns[0], 6);
            TestEqual(TEXT("Marengo deploys sixteen Austrian guns"), Guns[1], 16);
            FRegimentMissionProgress Progress(Preset, World);
            int32 Relief = 0;
            for (const auto& Regiment : World.scenario.regiments)
                if (Regiment.team == 0 && Progress.AwaitsReinforcement(Regiment.id))
                    Relief += int32(std::ranges::count(World.scenario.units, Regiment.id, &battle::UnitSpec::regiment));
            TestTrue(TEXT("Austria has the larger army at Marengo even after Desaix arrives"),
                Relief > 0 && Figures[1] > Figures[0] && Figures[1] - Figures[0] < Relief);
        }
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentNapoleonicDeploymentsTest, "RegimentBattle.HistoricalBenchmark.NapoleonicDeployments",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentNapoleonicDeploymentsTest::RunTest(const FString&)
{
    // Each box is a sector of the playable episode, in metres in the native terrain frame.
    const struct { FGuid Id; int32 Slot; float MinX, MaxX, MinY, MaxY; const TCHAR* Sector; } Cases[] = {
        {FGuid(0x99B894D5, 0xBDAE4DEC, 0x91627D84, 0xD24FE7C9), 4, -170, -45, 28, 125, TEXT("Marengo: Kellermann on the French right")},
        {FGuid(0x478F6CC7, 0x240352E4, 0xA8BA99FC, 0xF4DF769A), 7, -25, 55, 85, 180, TEXT("Pratzen: allied column descending south")},
        {FGuid(0x33BC0C6F, 0x226A5081, 0x95759648, 0xC085EA58), 6, 0, 42, -55, 15, TEXT("Jena: Tauentzien's outposts at the crest")},
        {BorodinoId, 5, -235, -125, 125, 205, TEXT("Borodino: French cavalry set back on the southern approach")},
        {FGuid(0x6DC62DF8, 0x9CFA521A, 0xB4829690, 0x956C5B22), 5, -165, -70, -50, 50, TEXT("Wachau: French batteries between the villages")},
        {WaterlooId, 7, 0, 50, -200, -135, TEXT("Waterloo: Hougoumont outpost")},
    };
    for (const auto& Item : Cases)
    {
        FMissionPreset Preset;
        if (!TestTrue(Item.Sector, RegimentMissionPresets::LoadBuiltIn(Item.Id, Preset)))
            continue;
        FText Error;
        const auto Preview = BuildMissionAuthoringPreview(Preset, Error);
        if (!TestTrue(Preset.Name + TEXT(" creates a tactical world: ") + Error.ToString(),
            Preview.IsSet() && Preview->bTactical))
            continue;
        int32 Enabled = 0;
        for (const auto& Entry : Preset.Roster)
            Enabled += Entry.bEnabled;
        TestEqual(Preset.Name + TEXT(" deploys every enabled regiment"), Preview->Spawns.Num(), Enabled);
        for (const auto& Issue : Preview->Diagnostics)
            AddError(Preset.Name + TEXT(" ") + Issue.Message.ToString());
        const auto* Spawn = Preview->Spawns.FindByPredicate([&](const auto& S) { return S.Slot == Item.Slot; });
        TestTrue(Item.Sector, Spawn && Spawn->Actual.position.x >= Item.MinX && Spawn->Actual.position.x <= Item.MaxX &&
            Spawn->Actual.position.y >= Item.MinY && Spawn->Actual.position.y <= Item.MaxY);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHistoricalAuthoredDeploymentTest,
    "RegimentBattle.HistoricalBenchmark.AuthoredDeployments",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHistoricalAuthoredDeploymentTest::RunTest(const FString&)
{
    const FString Directory = FPaths::ProjectContentDir() / TEXT("Battle/HistoricalPresets");
    const FGuid CannaeExercise(0x39FA5E9A, 0x273F4DCE, 0xB950627B, 0xFA9D8921);
    const FGuid Poltava(0x655310A0, 0x48854A4A, 0xBDE3DE48, 0x9EE8DA84);
    const FGuid WaterlooExercise(0xB04051C2, 0x38784B79, 0xA4845C24, 0x8086264C);
    int32 HistoricalCount = 0;
    for (const auto& Item : RegimentMissionPresets::List(Directory))
    {
        FMissionPreset Preset;
        FText Error;
        if (!TestTrue(Item.Name + TEXT(" loads: ") + Error.ToString(),
            RegimentMissionPresets::Load(Directory, Item.Id, Preset, Error)))
            continue;
        if (Preset.Era.Id == TEXT("fantasy") || Preset.Era.Id == TEXT("magical_medieval") ||
            Item.Id == CannaeExercise || Item.Id == Poltava || Item.Id == WaterlooExercise)
            continue;
        ++HistoricalCount;
        const auto Preview = BuildMissionAuthoringPreview(Preset, Error);
        if (!TestTrue(Preset.Name + TEXT(" builds its starting positions: ") + Error.ToString(),
            Preview.IsSet() && Preview->bTactical))
            continue;
        int32 Enabled = 0;
        for (const auto& Entry : Preset.Roster)
            Enabled += Entry.bEnabled;
        TestEqual(Preset.Name + TEXT(" places every enabled regiment"), Preview->Spawns.Num(), Enabled);
        for (const auto& Issue : Preview->Diagnostics)
            AddError(Preset.Name + TEXT(" · ") + Issue.Message.ToString());
    }
    TestTrue(TEXT("The historical data directory was audited"), HistoricalCount > 0);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHistoricalArrivalTest,
    "RegimentBattle.HistoricalBenchmark.ScriptedArrivals",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHistoricalArrivalTest::RunTest(const FString&)
{
    const struct { FGuid Id; battle::RegimentId Lead; battle::RegimentId Relief; int32 Seconds; } Cases[] = {
        {FGuid(0x115D6F1C, 0x63C940E8, 0x8FE9C6BD, 0x3E612001), {1}, {6}, 55},
        {FGuid(0x99B894D5, 0xBDAE4DEC, 0x91627D84, 0xD24FE7C9), {1}, {4}, 65},
    };
    for (const auto& Case : Cases)
    {
        FMissionPreset Preset;
        if (!TestTrue(TEXT("The relief battle loads"), RegimentMissionPresets::LoadBuiltIn(Case.Id, Preset)))
            continue;
        auto Created = MakeHistoricalWorld(Preset);
        if (!TestTrue(Preset.Name + TEXT(" builds its starting armies"), bool(Created)))
            continue;
        auto& World = Created.value;
        FRegimentMissionProgress Progress(Preset, World);
        const auto* Lead = battle::FindRegiment(World, Case.Lead);
        TestTrue(Preset.Name + TEXT(" deploys the battalion delaying the enemy"), Lead && !Lead->units.empty());
        TestTrue(Preset.Name + TEXT(" keeps the relief battalion off the map"),
            Progress.AwaitsReinforcement(Case.Relief));
        const auto Arrival = battle::Tick(Case.Seconds) * FRegimentBattlePlayback::StepsPerSecond;
        World.tick = Arrival - 1;
        Progress.Update(World);
        TestTrue(Preset.Name + TEXT(" keeps relief in reserve until its arrival"),
            Progress.AwaitsReinforcement(Case.Relief));
        ++World.tick;
        Progress.Update(World);
        const auto* Relief = battle::FindRegiment(World, Case.Relief);
        TestTrue(Preset.Name + TEXT(" brings relief into battle at its assigned time"),
            Progress.ReinforcementsArrivedAt(World.tick) && Relief && !Relief->units.empty());
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentAuthoringPreviewTest, "RegimentBattle.HistoricalBenchmark.Preview",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentAuthoringPreviewTest::RunTest(const FString&)
{
    FMissionPreset Preset;
    Preset.Terrain = battle::MarchTerrain::StoneWalls;
    Preset.bDirectDeployment = true;
    for (auto& Entry : Preset.Roster)
        Entry.bEnabled = false;
    for (int32 Slot : {0, 1, MissionRegimentsPerTeam})
    {
        Preset.Roster[Slot].bEnabled = true;
        Preset.Roster[Slot].StartX = Slot == MissionRegimentsPerTeam ? 2.f : -18.f;
        Preset.Roster[Slot].StartY = -12.f;
    }
    FText Error;
    TestTrue(TEXT("Recoverable deployment remains a valid saved scenario"),
        RegimentMissionPresets::Validate(Preset, Error));
    const auto Preview = BuildMissionAuthoringPreview(Preset, Error);
    if (!TestTrue(TEXT("The authoring tool builds actual deployment geometry"), Preview.IsSet()))
        return false;
    TestEqual(TEXT("Preserves the center-to-edge field width"), Preview->Field.HalfWidth(), 60.f);
    TestTrue(TEXT("Includes the blocking stone wall geometry"),
        Preview->Terrain.ContainsByPredicate([](const auto& Area)
        { return Area.feature == battle::TerrainFeature::StoneWall && Area.min_x <= 0.f && Area.max_x >= 0.f; }));
    if (!TestEqual(TEXT("Only active regiments get spawn footprints"), Preview->Spawns.Num(), 3))
        return false;
    const auto& BlueLead = Preview->Spawns[0];
    const auto& BlueSecond = Preview->Spawns[1];
    const auto& Orange = Preview->Spawns[2];
    TestEqual(TEXT("The leading stable slot stays exactly where authored"), BlueLead.Actual.position.x, -18.f);
    TestTrue(TEXT("The second overlapping slot shows where the runtime relocated it"),
        BlueSecond.Actual.position != BlueSecond.Requested.position);
    TestTrue(TEXT("The orange slot next to the wall moves clear of its requested footprint"),
        Orange.Actual.position != Orange.Requested.position && Orange.Actual.position.x > 2.f);
    TestTrue(TEXT("A diagnostic identifies the two overlapping slot IDs"),
        Preview->Diagnostics.ContainsByPredicate([](const auto& Finding)
        { return Finding.Slot == 1 && Finding.OtherSlot == 0 && Finding.Kind == EMissionAuthoringIssue::Overlap; }));
    TestTrue(TEXT("A diagnostic identifies the walled-off requested footprint"),
        Preview->Diagnostics.ContainsByPredicate([](const auto& Finding)
        { return Finding.Slot == MissionRegimentsPerTeam && Finding.Kind == EMissionAuthoringIssue::Obstructed; }));
    const auto Created = MakeHistoricalWorld(Preset);
    if (!TestTrue(TEXT("The preview's scenario also starts in the runtime"), bool(Created)))
        return false;
    for (const auto& Spawn : Preview->Spawns)
    {
        const auto* Regiment = battle::FindRegiment(Created.value, {uint64(Spawn.Slot + 1)});
        if (!TestNotNull(TEXT("Every painted footprint refers to a runtime slot"), Regiment))
            return false;
        const auto RuntimeSize = battle::Footprint(*Regiment);
        TestTrue(TEXT("Footprint matches the actual formation"),
            Spawn.Size.width_m == RuntimeSize.width_m && Spawn.Size.depth_m == RuntimeSize.depth_m &&
            Spawn.Actual.position == Regiment->pose.position);
    }
    return !HasAnyErrors();
}

#endif

#endif
