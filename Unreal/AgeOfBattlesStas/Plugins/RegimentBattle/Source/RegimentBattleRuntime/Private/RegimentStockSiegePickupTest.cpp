#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "RegimentGameModules.h"
#include "RegimentMissionScenario.h"
#include "RegimentOfficerOrders.h"

THIRD_PARTY_INCLUDES_START
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/Simulation.h"
THIRD_PARTY_INCLUDES_END

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentStockSiegePickupTest, "RegimentBattle.Eras.StockSiegePickup",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentStockSiegePickupTest::RunTest(const FString& Parameters)
{
    using namespace battle;
    const auto Items = RegimentGameModules::PlayablePresets(TEXT("ancient"), FString{});
    const auto* Item = Items.FindByPredicate([](const auto& Entry) { return Entry.Id == MissionAntiqueFortressAttackId; });
    if (!TestNotNull(TEXT("The stock Persian attack is listed"), Item))
        return false;
    FMissionPreset Preset;
    FText Error;
    if (!TestTrue(TEXT("The stock Persian attack opens from the game module"),
        RegimentGameModules::LoadPlayable(TEXT("ancient"), FString{}, *Item, Preset, Error)))
        return false;
    const auto Opening = MakeMissionOpening(Preset);
    const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
    auto Created = CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("The stock attack creates a tactical world"), bool(Created)))
        return false;
    auto& World = Created.value;
    if (!TestEqual(TEXT("Both ladder and ram are staged"), int32(World.siege_equipment.size()), 2))
        return false;
    const auto Ram = std::ranges::find(World.siege_equipment, SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
    const auto Ladder = std::ranges::find(World.siege_equipment, SiegeEquipmentKind::Ladder, &SiegeEquipmentState::kind);
    if (!TestTrue(TEXT("The two staged props have different kinds"),
        Ram != World.siege_equipment.end() && Ladder != World.siege_equipment.end()))
        return false;
    const uint32 RamId = uint32(Ram - World.siege_equipment.begin() + 1);
    const auto MainOfficer = RegimentOfficerOrders::FindOfficer(World, 0);
    if (!TestTrue(TEXT("The normal player picker resolves the Persian commander"), bool(MainOfficer)) ||
        !TestTrue(TEXT("The normal commander can be possessed"), AcquireControl(World, MainOfficer) == Status::Ok))
        return false;
    const auto LocalRegiments = RegimentOfficerOrders::Regiments(World, MainOfficer);
    if (!TestFalse(TEXT("The command panel has a regiment to receive the pickup"), LocalRegiments.empty()))
        return false;
    Command Claim;
    Claim.kind = CommandKind::ClaimSiegeEquipment;
    Claim.unit = MainOfficer;
    Claim.regiment = LocalRegiments.front();
    Claim.siege_segment = RamId;
    TestTrue(TEXT("The default Persian command panel enables taking the ram at stock spawn"),
        AssessFortressPickup(World, Claim) == FortressPickupStatus::Ready);

    const auto Other = std::ranges::find_if(World.officers, [&](const auto& Candidate)
    {
        const auto* Figure = FindUnit(World, Candidate.unit);
        const auto* Company = Figure ? FindRegiment(World, Figure->regiment) : nullptr;
        return Candidate.role == 2 && Company && Company->team == 0 &&
            Candidate.unit != MainOfficer && Distance(Company->pose.position, Ram->pose.position) > 13.f &&
            std::ranges::none_of(Company->units, [&](auto Id) {
                return IsSiegeEngine(FindUnit(World, Id)->platform);
            }) &&
            std::ranges::count_if(Company->units, [&](auto Id) {
                const auto* Member = FindUnit(World, Id);
                return Member && !Member->archer && Member->platform == BattlePlatform::None;
            }) >= 6;
    });
    if (!TestTrue(TEXT("A real stock flank officer starts far enough to require the pickup march"),
        Other != World.officers.end()) ||
        !TestTrue(TEXT("The player can switch to that officer"), AcquireControl(World, Other->unit) == Status::Ok))
        return false;
    Claim.unit = Other->unit;
    Claim.regiment = FindUnit(World, Other->unit)->regiment;
    if (!TestTrue(TEXT("The flank infantry can take the distant ram"), CanClaimFortressEquipment(World, Claim)))
        return false;

    const auto Grid = MakeMissionNavigation(Scenario.obstacles, Preset.Field);
    const CommandEnvelope Input{World.tick, 1, Claim};
    if (!TestTrue(TEXT("The player's ram command enters the ordinary simulation"), bool(Step(World, std::span{&Input, 1}, {}, Grid))))
        return false;
    TestTrue(TEXT("The selected ram receives the march order"), Ram->phase == SiegeEquipmentPhase::Approaching);
    TestTrue(TEXT("The ladder stays parked"), Ladder->phase == SiegeEquipmentPhase::Parked);
    TestTrue(TEXT("The pickup initially assigns the regiment, not a teleporting crew"),
        Ram->crew_regiment == Claim.regiment && !Ram->crew.front());
    for (int32 TickIndex = 0; TickIndex < 650 && Ram->phase == SiegeEquipmentPhase::Approaching; ++TickIndex)
        if (!Step(World, {}, {}, Grid))
            break;
    TestTrue(TEXT("The actual stock regiment reaches its ram and assigns a crew"), Ram->phase == SiegeEquipmentPhase::Carrying);
    TestEqual(TEXT("Four distinct actual infantrymen staff the stock ram"),
        int32(std::ranges::count_if(Ram->crew, [](auto Id) { return bool(Id); })), 4);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentStockSiegeArtilleryTest, "RegimentBattle.Eras.StockSiegeArtillery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentStockSiegeArtilleryTest::RunTest(const FString& Parameters)
{
    using namespace battle;
    for (const auto Id : {MissionAntiqueFortressId, MissionAntiqueFortressAttackId})
    {
        FMissionPreset Preset;
        if (!TestTrue(TEXT("The stock fortress mission loads"), RegimentMissionPresets::LoadBuiltIn(Id, Preset)))
            return false;
        const auto Opening = MakeMissionOpening(Preset);
        const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
        auto Created = CreateWorld(Scenario, 42);
        if (!TestTrue(TEXT("The stock fortress mission creates a tactical world"), bool(Created)))
            return false;
        auto& World = Created.value;
        auto Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
        bool bBreached = false;
        bool bCatapultShotAtPost = false;
        bool bCatapultShotAtBallista = false;
        bool bBallistaShotAtCatapult = false;
        bool bBallistaShotAtInfantry = false;
        for (int32 TickIndex = 0; TickIndex < 1400; ++TickIndex)
        {
            const auto Obstacles = World.scenario.obstacles.size();
            if (!Step(World, {}, {}, Navigation))
            {
                AddError(Preset.Name + TEXT(" — the stock battle failed to advance"));
                return false;
            }
            if (World.scenario.obstacles.size() != Obstacles)
                Navigation = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
            for (const auto& Event : World.events)
            {
                bBreached |= Event.kind == EventKind::SiegeBreached;
                if (Event.kind != EventKind::AttackLaunched || !Event.projectile)
                    continue;
                const auto* Source = FindUnit(World, Event.source);
                const auto* Target = FindUnit(World, Event.target);
                if (!Source || !Target)
                    continue;
                if (bBreached && Source->platform == BattlePlatform::Catapult)
                {
                    const auto* Post = FindRegiment(World, Target->regiment);
                    bCatapultShotAtPost |= Target->platform == BattlePlatform::None && Post && Post->wall_detachment;
                    bCatapultShotAtBallista |= Target->platform == BattlePlatform::Ballista;
                }
                if (Source->platform == BattlePlatform::Ballista)
                {
                    bBallistaShotAtCatapult |= Target->platform == BattlePlatform::Catapult;
                    bBallistaShotAtInfantry |= Target->platform == BattlePlatform::None && Target->troop == UnitTroop::Infantry;
                }
            }
            if (bCatapultShotAtPost && bCatapultShotAtBallista && bBallistaShotAtCatapult && bBallistaShotAtInfantry)
                break;
        }
        TestTrue(Preset.Name + TEXT(" — catapults attack occupied posts after a breach"), bCatapultShotAtPost);
        TestTrue(Preset.Name + TEXT(" — catapults attack the tower artillery after a breach"), bCatapultShotAtBallista);
        TestTrue(Preset.Name + TEXT(" — tower artillery has a clear shot at a catapult"), bBallistaShotAtCatapult);
        TestTrue(Preset.Name + TEXT(" — tower artillery also shoots infantry"), bBallistaShotAtInfantry);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPalaepaphosSiegeTest, "RegimentBattle.Eras.PalaepaphosSiege",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPalaepaphosSiegeTest::RunTest(const FString& Parameters)
{
    using namespace battle;
    const auto Items = RegimentGameModules::PlayablePresets(TEXT("ancient"), FString{});
    const auto* Item = Items.FindByPredicate([](const auto& Entry) { return Entry.Id == MissionPalaepaphosId; });
    if (!TestNotNull(TEXT("Palaepaphos has a separate Antiquity entry"), Item))
        return false;
    TestTrue(TEXT("Palaepaphos is shown as a historical battle"), Item->bHistorical);
    FMissionPreset Preset;
    FText Error;
    if (!TestTrue(TEXT("The Palaepaphos battle loads from the menu"),
        RegimentGameModules::LoadPlayable(TEXT("ancient"), FString{}, *Item, Preset, Error)))
        return false;
    if (!RegimentMissionPresets::Validate(Preset, Error))
    {
        AddError(FString::Printf(TEXT("The Palaepaphos preset must pass runtime validation: %s"), *Error.ToString()));
        return false;
    }
    const auto Opening = MakeMissionOpening(Preset);
    const auto Scenario = BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart);
    auto Created = CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("Palaepaphos assembles the authored world"), bool(Created)))
        return false;
    auto& World = Created.value;
    if (!TestTrue(TEXT("Blue defends the fortress and orange starts outside"),
        Scenario.fortress && Scenario.fortress->defending_team == 0))
        return false;
    TestFalse(TEXT("No siege artillery deploys circa 498 BCE"), std::ranges::any_of(Scenario.units, [](const auto& Unit)
    {
        return Unit.platform == BattlePlatform::Catapult || Unit.platform == BattlePlatform::Ballista;
    }));
    const uint32 GateId = FortressGateSegment(World);
    if (!TestTrue(TEXT("The offset gate starts closed and damageable"), GateId && SiegeSegmentIntact(World, GateId)))
        return false;
    const auto& Gate = Scenario.siege_segments[GateId - 1].bounds;
    const float GateY = .5f * (Gate.min_y + Gate.max_y);
    TestTrue(TEXT("The gate is offset toward one flank"), GateY > Scenario.fortress->center.y + 3.f);
    const auto Grid = MakeMissionNavigation(Scenario.obstacles, Preset.Field);
    bool bEntered = false;
    for (int32 TickIndex = 0; TickIndex < 2400 && !bEntered; ++TickIndex)
    {
        if (!TestTrue(TEXT("The ordinary siege simulation advances"), bool(Step(World, {}, {}, Grid))))
            return false;
        if (!SiegeSegmentIntact(World, GateId))
            bEntered = std::ranges::any_of(World.units, [&](const auto& Unit)
            {
                const auto P = Unit.pose.position;
                return Unit.alive && UnitTeam(World, Unit) == 1 && P.z < .25f && P.x > Gate.max_x + 1.f &&
                    FMath::Abs(P.y - GateY) < 8.f && P.x < Scenario.fortress->center.x + Scenario.fortress->half_width;
            });
    }
    TestFalse(TEXT("The autonomous Persian ram breaks this gate"), SiegeSegmentIntact(World, GateId));
    TestTrue(TEXT("Persian soldiers reach the near courtyard after the gate opens"), bEntered);
    return !HasAnyErrors();
}

#endif
