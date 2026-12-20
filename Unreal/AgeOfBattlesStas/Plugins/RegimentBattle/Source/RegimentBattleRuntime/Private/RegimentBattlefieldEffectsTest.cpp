#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RegimentBattlefieldEffects.h"

THIRD_PARTY_INCLUDES_START
#include "battle/MarchMission.h"
#include "battle/World.h"
THIRD_PARTY_INCLUDES_END

namespace
{
battle::UnitState EffectsShooter(uint64 Id, float Y, battle::BattlePlatform Platform = battle::BattlePlatform::None)
{
    battle::UnitState Unit;
    Unit.id = {Id};
    Unit.regiment = {1};
    Unit.pose.position.y = Y;
    Unit.platform = Platform;
    Unit.ranged_weapon = battle::RangedWeapon::Musket;
    return Unit;
}

battle::BattleEvent EffectsEvent(battle::EventKind Kind, uint64 Shooter)
{
    battle::BattleEvent Event;
    Event.kind = Kind;
    Event.source = {Shooter};
    return Event;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentBlackPowderPresentationTest, "RegimentBattle.Effects.BlackPowder",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentBlackPowderPresentationTest::RunTest(const FString&)
{
    battle::World World;
    World.tick = 1;
    World.units = {EffectsShooter(1, -3.f), EffectsShooter(2, -2.9f), EffectsShooter(3, 3.f),
        EffectsShooter(4, 0.f, battle::BattlePlatform::FieldGun)};
    const FRegimentEffectView View{FVector(-500, 0, 160)};
    constexpr auto Terrain = battle::MarchTerrain::OpenField;
    FRegimentBattlefieldEffects Effects;
    TArray<FRegimentEffectSprite> Sprites;

    World.events = {EffectsEvent(battle::EventKind::AttackLaunched, 1)};
    Effects.ObserveStep(World, FVector::ZeroVector, Terrain, View.Location);
    Effects.Collect(World, FVector::ZeroVector, View, Sprites);
    TestTrue(TEXT("Only confirmed gunpowder emissions create smoke"), Sprites.IsEmpty());

    ++World.tick;
    World.events = {EffectsEvent(battle::EventKind::SmokeCreated, 1),
        EffectsEvent(battle::EventKind::SmokeCreated, 2), EffectsEvent(battle::EventKind::SmokeCreated, 3),
        EffectsEvent(battle::EventKind::SmokeCreated, 4)};
    Effects.ObserveStep(World, FVector::ZeroVector, Terrain, View.Location);
    Effects.ObserveStep(World, FVector::ZeroVector, Terrain, View.Location);
    Effects.Collect(World, FVector::ZeroVector, View, Sprites);
    if (!TestEqual(TEXT("Nearby muskets share a puff and distant sections of the front stay separate"), Sprites.Num(), 3))
        return false;
    const auto* Cannon = Sprites.FindByPredicate([](const auto& Sprite)
    {
        return Sprite.Kind == ERegimentEffectKind::Cannon;
    });
    const auto* Musket = Sprites.FindByPredicate([](const auto& Sprite)
    {
        return Sprite.Kind == ERegimentEffectKind::Musket;
    });
    if (!TestTrue(TEXT("Both gunpowder profiles are present"), Cannon && Musket))
        return false;
    TestTrue(TEXT("Artillery is larger and denser"), Cannon->HalfWidth > Musket->HalfWidth &&
        Cannon->HalfHeight > Musket->HalfHeight && Cannon->Tint.A > Musket->Tint.A);
    TestTrue(TEXT("Infantry smoke is shallow across the front"), Musket->HalfHeight < Musket->HalfWidth * .5f);
    const float InitialMusketWidth = Musket->HalfWidth;
    TestEqual(TEXT("Presentation does not create tactical smoke"), World.smoke.size(), size_t(0));

    FRegimentEffectView OfficerView = View;
    OfficerView.Observer = View.Location;
    World.scenario.obstacles.push_back({-2.f, -10.f, -1.f, 10.f, true, battle::TerrainFeature::StoneWall});
    Effects.Collect(World, FVector::ZeroVector, OfficerView, Sprites);
    TestTrue(TEXT("Smoke behind an officer's obscuring wall remains hidden"), Sprites.IsEmpty());
    Effects.Collect(World, FVector::ZeroVector, View, Sprites);
    TestEqual(TEXT("An elevated view can see the same front"), Sprites.Num(), 3);

    World.tick += 50;
    Effects.Collect(World, FVector::ZeroVector, View, Sprites);
    TestTrue(TEXT("Musket smoke visibly expands as the volley dissipates"), Sprites.ContainsByPredicate(
        [InitialMusketWidth](const auto& Sprite) {
            return Sprite.Kind == ERegimentEffectKind::Musket && Sprite.HalfWidth > InitialMusketWidth && Sprite.Tint.A > .22f;
        }));
    Effects.Collect(World, FVector::ZeroVector, View, Sprites, 95.0);
    TestEqual(TEXT("Both clouds still linger after seven seconds"), Sprites.Num(), 3);
    Effects.Collect(World, FVector::ZeroVector, View, Sprites, 125.0);
    TestTrue(TEXT("Cannon smoke outlasts musket smoke and continues to thin"),
        Sprites.Num() == 1 && Sprites[0].Kind == ERegimentEffectKind::Cannon &&
        Sprites[0].Tint.A < .42f && Sprites[0].Tint.A > .065f);
    Effects.Collect(World, FVector::ZeroVector, OfficerView, Sprites, 125.0);
    TestTrue(TEXT("An occluded effect continues to age after the battle"),
        Sprites.IsEmpty() && Effects.HasActivePuffs(World.tick, 125.0));
    Effects.Collect(World, FVector::ZeroVector, View, Sprites, 201.0);
    TestTrue(TEXT("The post-battle clock can finish dissipating a cloud"),
        Sprites.IsEmpty() && !Effects.HasActivePuffs(World.tick, 201.0));

    Effects.Reset();
    World.scenario.obstacles.clear();
    World.events.pop_back(); // Three muskets in one volley of one regiment.
    const FRegimentEffectView Overview{FVector(0, 0, 22000)};
    Effects.ObserveStep(World, FVector::ZeroVector, Terrain, Overview.Location);
    Effects.Collect(World, FVector::ZeroVector, Overview, Sprites);
    TestTrue(TEXT("A distant volley shares one wider regimental cloud"),
        Sprites.Num() == 1 && Sprites[0].HalfWidth > InitialMusketWidth + 150.f);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMusketMuzzleTest, "RegimentBattle.Effects.PosedMusketMuzzle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMusketMuzzleTest::RunTest(const FString&)
{
    battle::World World;
    World.tick = 2;
    World.units = {EffectsShooter(1, -3.f), EffectsShooter(2, 3.f)};
    World.events = {EffectsEvent(battle::EventKind::SmokeCreated, 1), EffectsEvent(battle::EventKind::SmokeCreated, 2)};
    const FVector Origin = FVector::ZeroVector;
    const FRegimentEffectView View{FVector(-500, 0, 160)};
    const FVector Muzzle(81, -310, 110);
    FRegimentBattlefieldEffects Effects;
    TArray<FRegimentEffectSprite> Sprites;
    Effects.ObserveStep(World, Origin, battle::MarchTerrain::OpenField, View.Location);
    Effects.PlaceMusketMuzzle(1, World.tick + 1, Muzzle, FVector::RightVector);
    Effects.Collect(World, Origin, View, Sprites);
    const FVector Standing(70, 300, 147);
    TestTrue(TEXT("A stale launch identity cannot move a burst"),
        Sprites.ContainsByPredicate([&](const auto& Sprite) { return Sprite.Center.Equals(FVector(70, -300, 147), .01); }));

    Effects.PlaceMusketMuzzle(1, World.tick, Muzzle, FVector::RightVector);
    Effects.PlaceMusketMuzzle(1, World.tick, FVector(75, -306, 147), FVector::ForwardVector);
    Effects.Collect(World, Origin, View, Sprites);
    TestTrue(TEXT("The burst uses the posed muzzle exactly once"),
        Sprites.ContainsByPredicate([&](const auto& Sprite) { return Sprite.Center.Equals(Muzzle, .01); }));
    TestTrue(TEXT("The other shooter keeps the standing origin"),
        Sprites.ContainsByPredicate([&](const auto& Sprite) { return Sprite.Center.Equals(Standing, .01); }));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentCavalryDustPresentationTest, "RegimentBattle.Effects.CavalryDust",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentCavalryDustPresentationTest::RunTest(const FString&)
{
    constexpr auto Terrain = battle::MarchTerrain::OpenField;
    const FVector Origin = FVector::ZeroVector;
    const FRegimentEffectView Near{FVector(0, 0, 280)};
    const FRegimentEffectView Far{FVector(21500, 0, 280)};
    battle::World World;
    battle::RegimentState Cavalry;
    Cavalry.id = {1};
    Cavalry.units = {{1}};
    World.regiments = {Cavalry};
    auto Rider = EffectsShooter(1, 0.f);
    Rider.troop = battle::UnitTroop::Mounted;
    World.units = {Rider};
    FRegimentBattlefieldEffects Effects;
    TArray<FRegimentEffectSprite> Sprites;
    const auto MoveAndCollect = [&](float Travel, battle::MarchTerrain Map, const FRegimentEffectView& View)
    {
        World.tick += 6;
        World.regiments.front().pose.position.x += Travel;
        Effects.ObserveStep(World, Origin, Map, View.Location);
        Effects.Collect(World, Origin, View, Sprites);
    };
    MoveAndCollect(0.f, Terrain, Near);
    MoveAndCollect(.3f, Terrain, Near);
    TestTrue(TEXT("Slow cavalry produces no airborne dust"), Sprites.IsEmpty());
    MoveAndCollect(2.f, Terrain, Far);
    TestTrue(TEXT("Distant cavalry does not consume the effect pool"), Sprites.IsEmpty());
    Effects.Collect(World, Origin, Near, Sprites);
    TestTrue(TEXT("A camera cut does not reveal unrecorded out-of-range dust"), Sprites.IsEmpty());
    MoveAndCollect(2.f, battle::MarchTerrain::Peipus, Near);
    TestTrue(TEXT("Ice and snow cannot produce dry dust"), Sprites.IsEmpty());
    World.scenario.obstacles.push_back({-5.f, -5.f, 20.f, 5.f, false, battle::TerrainFeature::Marsh});
    MoveAndCollect(2.f, Terrain, Near);
    TestTrue(TEXT("Marsh excludes dust regardless of the map climate"), Sprites.IsEmpty());
    World.scenario.obstacles.clear();
    MoveAndCollect(2.f, Terrain, Near);
    if (!TestEqual(TEXT("One trail puff is emitted for the moving formation"), Sprites.Num(), 1))
        return false;
    TestTrue(TEXT("The trail is dust-colored and lies behind the advancing formation"),
        Sprites[0].Kind == ERegimentEffectKind::Dust && Sprites[0].Tint.R > Sprites[0].Tint.B &&
        Sprites[0].Center.X < World.regiments.front().pose.position.x * 100.f);
    const float InitialAlpha = Sprites[0].Tint.A;
    Effects.Collect(World, Origin, Near, Sprites);
    TestEqual(TEXT("A paused simulation does not age the puff"), Sprites[0].Tint.A, InitialAlpha);
    MoveAndCollect(0.f, Terrain, Near);
    if (!TestEqual(TEXT("A stopped formation's trail lingers while dissipating"), Sprites.Num(), 1))
        return false;
    TestTrue(TEXT("The stopped trail is fading"), Sprites[0].Tint.A < InitialAlpha);
    Effects.Reset();
    Effects.Collect(World, Origin, Near, Sprites);
    TestTrue(TEXT("Reset clears the visible trail"), Sprites.IsEmpty());

    World.units.front().platform = battle::BattlePlatform::ScythedChariot;
    MoveAndCollect(0.f, Terrain, Near);
    MoveAndCollect(2.f, Terrain, Near);
    TestTrue(TEXT("Chariot trails are limited to the dry ancient kit"), Sprites.IsEmpty());
    Effects.Reset();
    MoveAndCollect(0.f, battle::MarchTerrain::Gaugamela, Near);
    MoveAndCollect(2.f, battle::MarchTerrain::Gaugamela, Near);
    TestEqual(TEXT("A moving chariot formation raises one puff at Gaugamela"), Sprites.Num(), 1);
    Effects.Reset();

    World.regiments.clear();
    World.units.clear();
    World.tick = 6;
    for (uint64 Id = 1; Id <= 64; ++Id)
    {
        auto Formation = Cavalry;
        Formation.id = {Id};
        Formation.units = {{Id}};
        Formation.pose.position.y = float(Id % 8);
        World.regiments.push_back(Formation);
        Rider.id = {Id};
        Rider.regiment = {Id};
        World.units.push_back(Rider);
    }
    Effects.ObserveStep(World, Origin, Terrain, Near.Location);
    World.tick += 6;
    for (auto& Formation : World.regiments)
        Formation.pose.position.x += 2.f;
    Effects.ObserveStep(World, Origin, Terrain, Near.Location);
    Effects.Collect(World, Origin, Near, Sprites);
    TestTrue(TEXT("Massed cavalry shares a strict, small trail budget"), Sprites.Num() > 0 && Sprites.Num() <= 12);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentGroundStrikeTest, "RegimentBattle.Effects.GroundStrike",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentGroundStrikeTest::RunTest(const FString&)
{
    battle::World World;
    World.tick = 40;
    const FRegimentEffectView View{FVector(-400, 0, 170)};
    FRegimentBattlefieldEffects Effects;
    TArray<FRegimentEffectSprite> Sprites;
    Effects.ObserveGroundStrike(World, FVector::ZeroVector, View.Location, {0, 0, 102},
        FVector::ForwardVector, World.tick + 1);
    Effects.Collect(World, FVector::ZeroVector, View, Sprites);
    TestTrue(TEXT("A strike waits for the presentation clock to reach the endpoint"), Sprites.IsEmpty());
    TestTrue(TEXT("A pending strike keeps the post-battle effects clock active"), Effects.HasActivePuffs(World.tick, 0.0));
    Effects.Collect(World, FVector::ZeroVector, View, Sprites, 1.0);
    TestEqual(TEXT("A strike scheduled on the final tick can appear after the simulation stops"), Sprites.Num(), 1);
    ++World.tick;
    Effects.Collect(World, FVector::ZeroVector, View, Sprites);
    TestTrue(TEXT("The round shot has a small ground-level strike at the flight endpoint"),
        Sprites.Num() == 1 && Sprites[0].Kind == ERegimentEffectKind::Impact && Sprites[0].Center.Z < 55.);
    ++World.tick;
    World.scenario.obstacles.push_back({-3.f, -3.f, 3.f, 3.f, true, battle::TerrainFeature::River});
    Effects.ObserveGroundStrike(World, FVector::ZeroVector, View.Location, FVector::ZeroVector,
        FVector::ForwardVector, World.tick);
    Effects.Collect(World, FVector::ZeroVector, View, Sprites);
    TestEqual(TEXT("A shot into the water creates no soil sprite"), Sprites.Num(), 1);
    World.tick += 30;
    Effects.Collect(World, FVector::ZeroVector, View, Sprites);
    TestTrue(TEXT("The strike dissipates within a brief window"), Sprites.IsEmpty());
    return !HasAnyErrors();
}
#endif
