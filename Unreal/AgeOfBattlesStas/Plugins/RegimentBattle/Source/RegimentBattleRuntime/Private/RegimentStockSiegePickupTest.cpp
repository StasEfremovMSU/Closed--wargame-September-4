#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "RegimentGameModules.h"
#include "RegimentMissionScenario.h"
#include "RegimentOfficerOrders.h"

THIRD_PARTY_INCLUDES_START
#include "battle/FortressEquipment.h"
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

#endif