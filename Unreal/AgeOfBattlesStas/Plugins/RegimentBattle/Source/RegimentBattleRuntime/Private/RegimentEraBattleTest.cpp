#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentEraCatalog.h"
#include "RegimentMissionScenario.h"
#include "battle/Snapshot.h"
#include "battle/Simulation.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentEraBattleTest, "RegimentBattle.Eras.PlayableBattles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentEraBattleTest::RunTest(const FString& Parameters)
{
    for (const TCHAR* EraId : {TEXT("ancient"), TEXT("high_medieval")})
    {
        const auto* Era = RegimentEraCatalog::Find(EraId);
        if (!TestNotNull(EraId, Era))
            continue;

        FMissionPreset Preset;
        if (!TestTrue(TEXT("The era scenario appears in the mission editor"),
            RegimentMissionPresets::LoadBuiltIn(Era->MissionId, Preset)))
            continue;

        FText Error;
        TestTrue(TEXT("The authored mission is valid"), RegimentMissionPresets::Validate(Preset, Error));
        const auto Opening = MakeMissionOpening(Preset.Roster, Preset.Terrain);
        const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
        TestEqual(TEXT("The era rule profile drives the simulation"), Scenario.rules.panic_fraction, Era->Rules.panic_fraction);
        TestEqual(TEXT("The era rule profile specifies ranged cohorts"), Scenario.rules.ranged_cohorts, Era->Rules.ranged_cohorts);
        TestEqual(TEXT("The default scenario deploys three regiments per army"), int32(Scenario.regiments.size()), 6);

        const auto* Blue = RegimentEraCatalog::FindFaction(*Era, Preset.Era.BlueFaction);
        const auto* Orange = RegimentEraCatalog::FindFaction(*Era, Preset.Era.OrangeFaction);
        if (!TestNotNull(TEXT("First faction resolves"), Blue) || !TestNotNull(TEXT("Second faction resolves"), Orange))
            continue;

        const auto CheckUnit = [&](const battle::Scenario& Candidate, size_t Index, const FRegimentEraFaction& Faction)
        {
            if (!TestTrue(TEXT("There is a frontline figure at the tested index"), Index < Candidate.units.size()))
                return;
            const auto& Unit = Candidate.units[Index];
            const auto& Profile = Faction.Troops[int32(ERegimentEraRole::Spearmen)];
            TestEqual(TEXT("Unit receives its era archetype name"), FString(UTF8_TO_TCHAR(Unit.name.c_str())), Profile.Name);
            TestEqual(TEXT("Unit receives armour from its army's archetype"), Unit.armour, Profile.Armour);
            TestEqual(TEXT("Unit receives weapon reach from the archetype"), Unit.weapon.range, Profile.Weapon.range);
        };
        CheckUnit(Scenario, 0, *Blue);
        Swap(Preset.Era.BlueFaction, Preset.Era.OrangeFaction);
        CheckUnit(BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart), 0, *Orange);

        auto First = battle::CreateWorld(Scenario, 42);
        auto Second = battle::CreateWorld(Scenario, 42);
        if (!TestTrue(TEXT("BattleCore accepts the era's battlefield"), bool(First) && bool(Second)))
            continue;
        const battle::GridNavigationService Navigation(Scenario.obstacles, 1.f, 121, 77, {-60.f, -38.f, 0.f});
        for (int32 Step = 0; Step < 60; ++Step)
        {
            if (!TestTrue(TEXT("Both simulations advance"), bool(battle::Step(First.value, {}, {}, Navigation)) &&
                    bool(battle::Step(Second.value, {}, {}, Navigation))))
                break;
        }
        TestTrue(TEXT("The new data gives a repeatable real-time battle"),
            battle::StateHash(First.value) == battle::StateHash(Second.value));
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentFormationDrillTest, "RegimentBattle.Eras.FormationDrill",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentFormationDrillTest::RunTest(const FString&)
{
    const auto Load = [this](const TCHAR* Id, FMissionPreset& Preset)
    {
        const auto* Era = RegimentEraCatalog::Find(Id);
        return TestNotNull(Id, Era) &&
            TestTrue(TEXT("The real era mission is available"), RegimentMissionPresets::LoadBuiltIn(Era->MissionId, Preset));
    };
    const auto Deploy = [](const FMissionPreset& Preset)
    {
        return BuildPresetBattle(Preset, MakeMissionOpening(Preset.Roster, Preset.Terrain), EMissionDeployment::AuthoredStart);
    };
    FMissionPreset Ancient;
    if (Load(TEXT("ancient"), Ancient))
    {
        Ancient.Era.BlueFaction = TEXT("rome");
        Ancient.Era.OrangeFaction = TEXT("macedon");
        Ancient.Roster[0].InfantryProfile = TEXT("legionaries");
        Ancient.Roster[MissionRegimentsPerTeam].InfantryProfile = TEXT("sarissa_phalanx");

        const auto Check = [this](const battle::Scenario& Scenario, battle::RegimentId Id,
            const TCHAR* Expected, bool bTight)
        {
            const auto Regiment = std::ranges::find(Scenario.regiments, Id, &battle::RegimentSpec::id);
            if (!TestTrue(TEXT("The authored regiment deploys"), Regiment != Scenario.regiments.end()))
                return 0.f;
            TestEqual(Expected, Regiment->formation.slot_stagger == 0.f, bTight);
            return Regiment->formation.slot_stagger;
        };
        const auto Scenario = Deploy(Ancient);
        Check(Scenario, {1}, TEXT("Roman legionaries retain even alignment"), true);
        const float Foot = Check(Scenario, {2}, TEXT("Ordinary foot varies slightly"), false);
        const float Cavalry = Check(Scenario, {3}, TEXT("Ordinary cavalry varies"), false);
        TestTrue(TEXT("Cavalry is less rigid than ordinary foot"), Cavalry > Foot);
        Check(Scenario, {MissionRegimentsPerTeam + 1}, TEXT("The Macedonian phalanx stays aligned"), true);
        Ancient.Era.OrangeFaction = TEXT("greece");
        Ancient.Roster[MissionRegimentsPerTeam].InfantryProfile = TEXT("hoplites");
        Check(Deploy(Ancient), {MissionRegimentsPerTeam + 1}, TEXT("Greek hoplites stay aligned"), true);
    }
    for (const TCHAR* Id : {TEXT("great_northern_war"), TEXT("napoleonic")})
    {
        FMissionPreset Preset;
        if (!Load(Id, Preset))
            continue;
        const auto Scenario = Deploy(Preset);
        TestTrue(TEXT("The line infantry-era mission deploys"), !Scenario.regiments.empty());
        for (const auto& Regiment : Scenario.regiments)
        {
            const auto Entry = Preset.Roster[Regiment.id.value - 1].Clamped();
            if (!Entry.bCavalry && Entry.Platform == battle::BattlePlatform::None)
                TestEqual(TEXT("Line infantry retains straight ranks"), Regiment.formation.slot_stagger, 0.f);
        }
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPeipusOpeningTest, "RegimentBattle.Eras.PeipusOpening",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPeipusOpeningTest::RunTest(const FString&)
{
    const FGuid PeipusId(0x8E7D530F, 0x47E5433E, 0x92ED12CA, 0x13FD89C8);
    constexpr battle::RegimentId Wing{MissionRegimentsPerTeam + 4};
    constexpr battle::RegimentId Knights{MissionRegimentsPerTeam + 1};
    FMissionPreset Preset;
    if (!TestTrue(TEXT("The built-in Peipus mission loads"),
            RegimentMissionPresets::LoadBuiltIn(PeipusId, Preset)) ||
        !TestTrue(TEXT("Peipus starts directly on the historical field"), Preset.StartsInBattle()))
        return false;
    const auto Opening = MakeMissionOpening(Preset);
    const auto Vanguards = std::ranges::find(Opening, Knights, &battle::MarchRegiment::id);
    if (!TestTrue(TEXT("The knight vanguard is authored in a wedge before deployment"),
            Vanguards != Opening.end() && Vanguards->formation.shape == battle::FormationShape::Wedge))
        return false;
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart), 42);
    if (!TestTrue(TEXT("The authored tactical battle deploys"), bool(Created)))
        return false;
    auto& World = Created.value;
    const auto* Centre = battle::FindRegiment(World, Knights);
    const auto* Flank = battle::FindRegiment(World, Wing);
    if (!TestTrue(TEXT("The two knight regiments deploy"), Centre && Flank) ||
        !TestTrue(TEXT("The main knight wedge exists on the first simulation tick"),
            Centre->formation.shape == battle::FormationShape::Wedge && !Centre->slots.empty()))
        return false;
    TestTrue(TEXT("The wing reserve retains its own formation"), Flank->formation.shape == battle::FormationShape::Rectangle);
    const auto Forward = battle::Forward(Centre->pose.yaw);
    const float Tip = battle::Dot(Centre->slots.front().position - Centre->pose.position, Forward);
    TestEqual(TEXT("The vanguard has exactly one rider at the apex"),
        int32(std::ranges::count_if(Centre->slots, [&](const auto& Slot)
        {
            return FMath::IsNearlyEqual(battle::Dot(Slot.position - Centre->pose.position, Forward), Tip, .01f);
        })), 1);
    const auto Initial = Centre->pose.position;
    const auto Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
    float Advance = 0.f;
    while (World.tick < 120 && Advance < 1.f)
    {
        if (!TestTrue(TEXT("The mission steps its actual opening orders"), bool(battle::Step(World, {}, {}, Navigation))))
            return false;
        if (!TestTrue(TEXT("The vanguard keeps the wedge while the opening orders take effect"),
                Centre->formation.shape == battle::FormationShape::Wedge))
            return false;
        Advance = battle::Dot(Centre->pose.position - Initial, Forward);
    }
    TestTrue(TEXT("The vanguard advances in its wedge"), Advance >= 1.f);
    return !HasAnyErrors();
}
#endif
