#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/StaticMesh.h"
#include "RegimentGameModules.h"
#include "RegimentMissionScenario.h"
#include "RegimentOfficerOrders.h"
#include "RegimentSiegePresentation.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Control.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/Simulation.h"
#include <map>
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
    auto Grid = MakeMissionNavigation(Scenario.obstacles, Preset.Field);
    for (int32 TickIndex = 0; TickIndex < 2400 && SiegeSegmentIntact(World, GateId); ++TickIndex)
    {
        if (!TestTrue(TEXT("The ordinary siege simulation advances"), bool(Step(World, {}, {}, Grid))))
            return false;
    }
    if (!TestFalse(TEXT("The autonomous Persian ram breaks this gate"), SiegeSegmentIntact(World, GateId)))
        return false;
    Grid = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);

    struct FInfantryTrack
    {
        UnitId Unit;
        RegimentId Regiment;
        Vec3 Previous;
        bool bCrossedGate = false;
        bool bReachedCourt = false;
        bool bAdvancedInCourt = false;
        bool bHitDefender = false;
    };
    struct FRegimentIngress
    {
        int32 CrossedGate = 0;
        int32 ReachedCourt = 0;
        int32 AdvancedInCourt = 0;
        int32 InCourt = 0;
        int32 PeakInCourt = 0;
    };
    TArray<FInfantryTrack> Infantry;
    std::map<RegimentId, FRegimentIngress> Regiments;
    for (const auto& Unit : World.units)
        if (Unit.alive && Unit.regiment && UnitTeam(World, Unit) == 1 && Unit.troop != UnitTroop::Mounted &&
            Unit.platform == BattlePlatform::None && !Unit.archer)
        {
            Infantry.Add({Unit.id, Unit.regiment, Unit.pose.position});
            Regiments.try_emplace(Unit.regiment);
        }

    const auto& Fort = *Scenario.fortress;
    const float GatePlane = .5f * (Gate.min_x + Gate.max_x);
    int32 EngagedInfantry = 0;
    for (int32 TickIndex = 0; TickIndex < 1600 && World.outcome == BattleOutcome::Running; ++TickIndex)
    {
        if (!TestTrue(TEXT("Simulation advances after the breach"), bool(Step(World, {}, {}, Grid))))
            return false;
        for (auto& [Id, Regiment] : Regiments)
            Regiment.InCourt = 0;
        for (auto& Track : Infantry)
        {
            const auto* Unit = FindUnit(World, Track.Unit);
            if (!Unit->alive)
                continue;
            auto& Regiment = Regiments.at(Track.Regiment);
            const auto P = Unit->pose.position;
            const auto Previous = Track.Previous;
            Track.Previous = P;
            if (!Track.bCrossedGate && Previous.x < GatePlane && P.x >= GatePlane)
            {
                const float Fraction = (GatePlane - Previous.x) / (P.x - Previous.x);
                const float Y = std::lerp(Previous.y, P.y, Fraction);
                const float Z = std::lerp(Previous.z, P.z, Fraction);
                if (Y > Gate.min_y && Y < Gate.max_y && FMath::Abs(Z - Fort.center.z) < .25f)
                {
                    Track.bCrossedGate = true;
                    ++Regiment.CrossedGate;
                }
            }
            const bool bWithinCourt = P.x > GatePlane + Fort.wall_half_thickness &&
                P.x < Fort.center.x + Fort.half_width - Fort.wall_half_thickness &&
                FMath::Abs(P.y - Fort.center.y) < Fort.half_height - Fort.wall_half_thickness;
            if (!Track.bReachedCourt && Track.bCrossedGate && bWithinCourt && P.x > Gate.max_x + 5.f &&
                FMath::Abs(P.z - Fort.center.z) < .25f)
            {
                Track.bReachedCourt = true;
                ++Regiment.ReachedCourt;
            }
            // Count proven entrants while they fight in the court or on the
            // walls. Climbing inside the fort does not undo a successful entry.
            const bool bStillInFort = bWithinCourt || CanStandOnFortressDeck(World, P);
            if (Track.bReachedCourt && bStillInFort)
                ++Regiment.InCourt;
            if (Track.bReachedCourt && !Track.bAdvancedInCourt && bStillInFort &&
                (P.x > Gate.max_x + 10.f || FMath::Abs(P.y - GateY) > 6.f))
            {
                Track.bAdvancedInCourt = true;
                ++Regiment.AdvancedInCourt;
            }
        }
        for (auto& [Id, Regiment] : Regiments)
            Regiment.PeakInCourt = FMath::Max(Regiment.PeakInCourt, Regiment.InCourt);
        for (const auto& Event : World.events)
        {
            if (Event.kind != EventKind::Hit || Event.projectile || Event.amount <= 0.f)
                continue;
            const auto* Target = FindUnit(World, Event.target);
            if (!Target || UnitTeam(World, *Target) != Fort.defending_team)
                continue;
            auto* Track = Infantry.FindByPredicate([&](const FInfantryTrack& Figure) { return Figure.Unit == Event.source; });
            if (Track && Track->bReachedCourt && !Track->bHitDefender)
            {
                Track->bHitDefender = true;
                ++EngagedInfantry;
            }
        }
    }
    int32 CrossedGate = 0;
    int32 ReachedCourt = 0;
    int32 AdvancedInCourt = 0;
    int32 FormedCompanies = 0;
    for (const auto& [Id, Regiment] : Regiments)
    {
        CrossedGate += Regiment.CrossedGate;
        ReachedCourt += Regiment.ReachedCourt;
        AdvancedInCourt += Regiment.AdvancedInCourt;
        FormedCompanies += Regiment.PeakInCourt >= 6;
        AddInfo(FString::Printf(TEXT("Persian regiment %u: through gate %d, into courtyard %d, peak together %d, continued inside %d"),
            Id.value, Regiment.CrossedGate, Regiment.ReachedCourt, Regiment.PeakInCourt, Regiment.AdvancedInCourt));
    }
    TestTrue(FString::Printf(TEXT("At least twelve distinct infantry cross the gate and reach the courtyard (%d crossed, %d reached)"),
        CrossedGate, ReachedCourt), CrossedGate >= 12 && ReachedCourt >= 12);
    TestTrue(FString::Printf(TEXT("At least two regiments each get six living entrants inside the fort together (%d regiments)"),
        FormedCompanies), FormedCompanies >= 2);
    TestTrue(FString::Printf(TEXT("Most infantry entering the courtyard continue farther in or deploy to the flanks (%d of %d)"),
        AdvancedInCourt, ReachedCourt), AdvancedInCourt > ReachedCourt / 2);
    TestTrue(FString::Printf(TEXT("Multiple infantry who reached the courtyard deal melee damage to defenders (%d infantry)"),
        EngagedInfantry), EngagedInfantry >= 2);
    const auto Ram = std::ranges::find(World.siege_equipment, SiegeEquipmentKind::Ram, &SiegeEquipmentState::kind);
    if (!TestTrue(TEXT("The ram has parked and released its crew"),
        Ram != World.siege_equipment.end() && Ram->phase == SiegeEquipmentPhase::Emplaced && !Ram->crew_regiment))
        return false;
    const auto* RamMesh = LoadObject<UStaticMesh>(nullptr,
        TEXT("/BattleScenery/Meshes/AntiqueFortress/FortRam.FortRam"));
    if (!TestNotNull(TEXT("The ram mesh is available for the clearance check"), RamMesh))
        return false;
    const auto MeshBounds = RamMesh->GetBoundingBox();
    const auto P = Ram->pose.position;
    const auto ParkedBounds = MeshBounds.TransformBy(RegimentSiegePresentation::DeviceTransform(
        World, *Ram, FVector::ZeroVector, FVector(100. * P.x, 100. * P.y, 100. * P.z), 0., MeshBounds,
        [](const FVector&) { return 0.; }));
    TestTrue(FString::Printf(TEXT("The parked mesh clears the full gate lane (mesh %.2f..%.2f m, gate %.2f..%.2f m)"),
        ParkedBounds.Min.Y * .01, ParkedBounds.Max.Y * .01, Gate.min_y, Gate.max_y),
        ParkedBounds.Min.Y > 100. * Gate.max_y || ParkedBounds.Max.Y < 100. * Gate.min_y);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPalaepaphosSkirmishersTest, "RegimentBattle.Eras.PalaepaphosSkirmishers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPalaepaphosSkirmishersTest::RunTest(const FString&)
{
    using namespace battle;
    const auto Items = RegimentGameModules::PlayablePresets(TEXT("ancient"), FString{});
    const auto* Item = Items.FindByPredicate([](const auto& Entry) { return Entry.Id == MissionPalaepaphosId; });
    FMissionPreset Preset;
    FText Error;
    if (!TestTrue(TEXT("Palaepaphos loads from the historical battle menu"),
        Item && RegimentGameModules::LoadPlayable(TEXT("ancient"), FString{}, *Item, Preset, Error)))
        return false;
    const auto Scenario = BuildPresetBattle(Preset, MakeMissionOpening(Preset), EMissionDeployment::AuthoredStart);
    auto Created = CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("The authored formations deploy in the simulation"), bool(Created)))
        return false;
    auto& World = Created.value;

    struct FSkirmisher
    {
        int32 Team;
        const TCHAR* Name;
        RangedWeapon Weapon;
        uint32 Ammunition;
        bool bWallPost;
        RegimentId Regiment{};
        bool bLaunched = false;
    };
    FSkirmisher Skirmishers[] = {
        {0, TEXT("Метатели дротиков"), RangedWeapon::Javelin, 3, false},
        {0, TEXT("Пращники"), RangedWeapon::Sling, 8, false},
        {0, TEXT("Западная стена · пращники"), RangedWeapon::Sling, 8, true},
        {1, TEXT("Метатели дротиков"), RangedWeapon::Javelin, 3, false},
    };
    for (auto& Company : Skirmishers)
    {
        const FString Label = FString::Printf(TEXT("Team %d · %s"), Company.Team, Company.Name);
        const auto Regiment = std::ranges::find_if(World.regiments, [&](const RegimentState& Candidate)
        {
            return Candidate.team == Company.Team && Candidate.wall_detachment == Company.bWallPost &&
                FString(UTF8_TO_TCHAR(Candidate.name.c_str())).Contains(Company.Name);
        });
        if (!TestTrue(Label + TEXT(" has a named formation"), Regiment != World.regiments.end()))
            continue;
        Company.Regiment = Regiment->id;
        if (Company.bWallPost)
            TestTrue(Label + TEXT(" starts on the rampart deck"), Regiment->pose.position.z > 3.f);
        else
            TestTrue(Label + TEXT(" starts in loose order"), Regiment->loose_skirmish);
        const auto Armed = std::ranges::count_if(World.units, [&](const UnitState& Unit)
        {
            return Unit.regiment == Company.Regiment && Unit.alive && Unit.archer &&
                Unit.ranged_weapon == Company.Weapon && Unit.ammunition_remaining == Company.Ammunition;
        });
        TestTrue(Label + TEXT(" has specialist troops with the correct stock"),
            Armed >= (Company.bWallPost ? 2 : 6));
    }
    if (HasAnyErrors())
        return false;

    auto Grid = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
    for (int32 TickIndex = 0; TickIndex < 4000 && World.outcome == BattleOutcome::Running; ++TickIndex)
    {
        const auto Frame = Step(World, {}, {}, Grid);
        if (!Frame)
        {
            AddError(TEXT("The siege simulation failed to advance"));
            return false;
        }
        for (const auto& Event : Frame.value.events)
        {
            if (Event.kind == EventKind::SiegeBreached)
                Grid = MakeMissionNavigation(World.scenario.obstacles, Preset.Field);
            if (Event.kind != EventKind::AttackLaunched || !Event.projectile)
                continue;
            const auto* Source = FindUnit(World, Event.source);
            const auto* Target = FindUnit(World, Event.target);
            if (!Source || !Target)
                continue;
            for (auto& Company : Skirmishers)
                if (Source->regiment == Company.Regiment && Source->ranged_weapon == Company.Weapon &&
                    Source->ammunition_remaining < Company.Ammunition && UnitTeam(World, *Target) != Company.Team)
                    Company.bLaunched = true;
        }
        if (std::ranges::all_of(Skirmishers, &FSkirmisher::bLaunched))
            break;
    }
    for (const auto& Company : Skirmishers)
        TestTrue(FString::Printf(TEXT("Team %d · %s expends its own ammunition against the enemy"),
            Company.Team, Company.Name), Company.bLaunched);
    return !HasAnyErrors();
}

#endif
