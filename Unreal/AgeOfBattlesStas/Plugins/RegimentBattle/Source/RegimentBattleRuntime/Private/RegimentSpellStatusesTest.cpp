#if WITH_DEV_AUTOMATION_TESTS

#include "RegimentSpellStatuses.h"
#include "Misc/AutomationTest.h"
#include "RegimentBattleNotices.h"

namespace
{
using RegimentSpellStatuses::Collect;
using RegimentSpellStatuses::FTarget;
using battle::SpellKind;

battle::World StatusWorld()
{
    battle::World World;
    World.tick = 100;
    auto& Caster = World.units.emplace_back();
    Caster.id = {1};
    Caster.pose.position = {-12.f, 0.f, 0.f};
    auto& Hero = World.units.emplace_back();
    Hero.id = {2};
    Hero.regiment = {4};
    Hero.pose.position = {6.f, 3.f, 0.f};
    auto& Soldier = World.units.emplace_back();
    Soldier.id = {3};
    Soldier.regiment = {4};
    Soldier.pose.position = {8.f, 3.f, 0.f};
    auto& Regiment = World.regiments.emplace_back();
    Regiment.id = {4};
    Regiment.pose.position = {7.f, 3.f, 0.f};
    Regiment.units = {{2}, {3}};
    return World;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSpellStatusLifetimeTest, "RegimentBattle.Presentation.SpellStatuses.Lifetime",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSpellStatusLifetimeTest::RunTest(const FString&)
{
    battle::World World = StatusWorld();
    FRegimentBattleNotices Notices;
    const FText Haste = FText::FromString(TEXT("Ускорение"));
    Notices.ObserveSpell(Haste, 0, World.tick, FVector::ZeroVector, false);
    TestEqual(TEXT("Casting initially creates a transient notice"), Notices.GetEntries().Num(), 1);

    TArray<FTarget> Targets;
    Collect(World, Targets);
    TestTrue(TEXT("A casting notice alone has no applied status"), Targets.IsEmpty());

    World.tick = 120;
    World.magic_effects = {{{1}, {4}, SpellKind::BookAirHaste, 200}};
    Collect(World, Targets);
    TestEqual(TEXT("Resolving a status spell creates a target label"), Targets.Num(), 1);

    World.tick = 199;
    Notices.Expire(World.tick);
    TestTrue(TEXT("The casting notice has expired"), Notices.GetEntries().IsEmpty());
    Collect(World, Targets);
    if (TestEqual(TEXT("The active label outlives the casting notice"), Targets.Num(), 1))
    {
        if (TestEqual(TEXT("The label shows one spell name"), Targets[0].Names.Num(), 1))
            TestEqual(TEXT("The label uses the spell's full name"), Targets[0].Names[0].ToString(), Haste.ToString());
    }

    World.tick = 200;
    Collect(World, Targets);
    TestTrue(TEXT("The label disappears at the expiry tick"), Targets.IsEmpty());

    World.magic_effects.front().expires_tick = 0;
    World.tick = 2000;
    Collect(World, Targets);
    TestEqual(TEXT("A sustained effect remains visible without a fixed expiry"), Targets.Num(), 1);

    World.magic_effects.clear();
    Collect(World, Targets);
    TestTrue(TEXT("Removing an effect clears the label immediately"), Targets.IsEmpty());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSpellStatusAnchorTest, "RegimentBattle.Presentation.SpellStatuses.Anchor",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSpellStatusAnchorTest::RunTest(const FString&)
{
    battle::World World = StatusWorld();
    World.magic_effects = {
        {{1}, {4}, SpellKind::BookWaterDoubleBurden, 220, 0, {}, {2}},
        {{1}, {4}, SpellKind::BookAirHaste, 220},
        {{1}, {}, SpellKind::BookFireWall, 220, 0, {30.f, 10.f, 0.f}}};

    TArray<FTarget> Targets;
    Collect(World, Targets);
    TestEqual(TEXT("Only the affected hero and regiment receive target labels"), Targets.Num(), 2);

    World.units[1].pose.position.x = 65.f;
    World.regiments[0].pose.position.x = 66.f;
    ++World.tick;
    Collect(World, Targets);
    const auto* Hero = Targets.FindByPredicate([](const FTarget& Target) { return Target.Unit == battle::UnitId{2}; });
    const auto* Regiment = Targets.FindByPredicate([](const FTarget& Target) { return !Target.Unit && Target.Regiment == battle::RegimentId{4}; });
    if (TestNotNull(TEXT("An explicit hero target has its own label"), Hero))
        TestEqual(TEXT("The hero label follows the moving unit"), Hero->Position.x, 65.f);
    if (TestNotNull(TEXT("A regiment target has its own label"), Regiment))
        TestEqual(TEXT("The formation label follows the regiment beyond the spell's casting range"), Regiment->Position.x, 66.f);

    World.units[1].alive = false;
    World.regiments[0].units = {{3}};
    Collect(World, Targets);
    if (TestEqual(TEXT("A dead hero's spell does not move onto the surviving regiment"), Targets.Num(), 1))
    {
        TestTrue(TEXT("The remaining label belongs to the living regiment"),
            !Targets[0].Unit && Targets[0].Regiment == battle::RegimentId{4});
        TestEqual(TEXT("The surviving regiment keeps only its own spell"), Targets[0].Names.Num(), 1);
    }

    World.units[2].alive = false;
    World.regiments[0].units.clear();
    Collect(World, Targets);
    TestTrue(TEXT("A regiment with no living troops has no spell label"), Targets.IsEmpty());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSpellStatusOverlapTest, "RegimentBattle.Presentation.SpellStatuses.Overlap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSpellStatusOverlapTest::RunTest(const FString&)
{
    battle::World World = StatusWorld();
    auto& SecondCaster = World.units.emplace_back();
    SecondCaster.id = {8};
    SecondCaster.pose.position = {-8.f, 0.f, 0.f};
    World.magic_effects = {
        {{1}, {4}, SpellKind::BookAirHaste, 120},
        {{8}, {4}, SpellKind::BookAirHaste, 160},
        {{1}, {4}, SpellKind::BookFireArmor, 140}};

    TArray<FTarget> Targets;
    Collect(World, Targets);
    if (TestEqual(TEXT("Overlapping statuses use one label per target"), Targets.Num(), 1))
    {
        const auto& Names = Targets[0].Names;
        TestEqual(TEXT("Each different name appears once"), Names.Num(), 2);
        TestTrue(TEXT("The first spell appears by name"), Names.ContainsByPredicate([](const FText& Name)
        {
            return Name.ToString() == TEXT("Ускорение");
        }));
        TestTrue(TEXT("The other spell is visible on the same target"), Names.ContainsByPredicate([](const FText& Name)
        {
            return Name.ToString() == TEXT("Огненная броня");
        }));
    }

    World.tick = 140;
    Collect(World, Targets);
    if (TestEqual(TEXT("The later duplicate remains when the others expire"), Targets.Num(), 1))
    {
        if (TestEqual(TEXT("Only the surviving spell is shown"), Targets[0].Names.Num(), 1))
            TestEqual(TEXT("The surviving spell is haste"), Targets[0].Names[0].ToString(), FString(TEXT("Ускорение")));
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSpellStatusArmyTest, "RegimentBattle.Presentation.SpellStatuses.Army",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSpellStatusArmyTest::RunTest(const FString&)
{
    battle::World World = StatusWorld();
    World.units[0].regiment = {5};
    auto& AlliedRegiment = World.regiments.emplace_back();
    AlliedRegiment.id = {5};
    AlliedRegiment.units = {{1}};
    auto& Enemy = World.units.emplace_back();
    Enemy.id = {6};
    Enemy.regiment = {6};
    auto& EnemyRegiment = World.regiments.emplace_back();
    EnemyRegiment.id = {6};
    EnemyRegiment.team = 1;
    EnemyRegiment.units = {{6}};
    World.magic_effects = {{{1}, {}, SpellKind::BookNatureAbsoluteProtection, 200}};

    TArray<FTarget> Targets;
    Collect(World, Targets);
    TestEqual(TEXT("Army protection labels both living allied formations"), Targets.Num(), 2);
    for (const battle::RegimentId Id : {battle::RegimentId{4}, battle::RegimentId{5}})
    {
        const auto* Target = Targets.FindByPredicate([Id](const FTarget& Label) { return !Label.Unit && Label.Regiment == Id; });
        if (TestNotNull(TEXT("An allied regiment has its own army protection label"), Target) &&
            TestEqual(TEXT("Only the army protection applies"), Target->Names.Num(), 1))
        {
            TestEqual(TEXT("The label identifies army protection"), Target->Names[0].ToString(), FString(TEXT("Абсолютная защита")));
        }
    }
    TestFalse(TEXT("The enemy regiment is not labelled"), Targets.ContainsByPredicate([](const FTarget& Target)
    {
        return Target.Regiment == battle::RegimentId{6};
    }));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSpellStatusAuraTest, "RegimentBattle.Presentation.SpellStatuses.GroundAura",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSpellStatusAuraTest::RunTest(const FString&)
{
    battle::World World = StatusWorld();
    World.magic_effects = {{{1}, {}, SpellKind::BookWolfBlizzard, 200, 0, {7.f, 3.f, 0.f}}};

    TArray<FTarget> Targets;
    World.units[2].pose.position.x = 31.f;
    World.magic_effects.push_back(World.magic_effects.front());
    Collect(World, Targets);
    if (TestEqual(TEXT("Blizzard labels a regiment straddling the footprint once"), Targets.Num(), 1))
    {
        TestTrue(TEXT("The affected label is on the regiment"), !Targets[0].Unit && Targets[0].Regiment == battle::RegimentId{4});
        TestEqual(TEXT("One blizzard name is shown at the formation center"), Targets[0].Names.Num(), 1);
        TestEqual(TEXT("The label uses the formation center"), Targets[0].Position.x, 7.f);
    }

    World.regiments[0].pose.position.x = 30.f;
    Collect(World, Targets);
    TestTrue(TEXT("Blizzard has no label when only a fringe member is in the area"), Targets.IsEmpty());

    World.magic_effects.pop_back();
    World.magic_effects[0].spell = SpellKind::BookWolfSatiety;
    Collect(World, Targets);
    TestTrue(TEXT("Satiety does not affect a regiment with only a fringe member in the area"), Targets.IsEmpty());

    World.units[0].pose.position = {7.f, 3.f, 0.f};
    World.magic_effects[0].spell = SpellKind::BookWolfBlizzard;
    Collect(World, Targets);
    if (TestEqual(TEXT("Blizzard labels a solo unit inside the area"), Targets.Num(), 1))
        TestTrue(TEXT("The label identifies the solo unit"), Targets[0].Unit == battle::UnitId{1});
    World.tick = 200;
    Collect(World, Targets);
    TestTrue(TEXT("Expired weather clears its label"), Targets.IsEmpty());
    World.tick = 100;
    World.units[0].pose.position.x = -12.f;

    World.regiments[0].pose.position.x = 100.f;
    World.units[1].pose.position.x = 99.f;
    World.units[2].pose.position.x = 101.f;
    Collect(World, Targets);
    TestTrue(TEXT("Leaving the active area clears the label"), Targets.IsEmpty());

    World.magic_effects[0].unit = {1};
    World.magic_effects[0].result = -1;
    Collect(World, Targets);
    if (TestEqual(TEXT("A failed blizzard retains one backfire effect"), Targets.Num(), 1))
    {
        TestTrue(TEXT("Backfire labels its caster"), Targets[0].Unit == battle::UnitId{1});
        TestTrue(TEXT("The caster label identifies blocked magic"), Targets[0].Names.Num() == 1 &&
            Targets[0].Names[0].ToString().Contains(TEXT("магия заблокирована")));
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSpellStatusWerewolfTest, "RegimentBattle.Presentation.SpellStatuses.Werewolf",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSpellStatusWerewolfTest::RunTest(const FString&)
{
    battle::World World = StatusWorld();
    for (const battle::UnitId Id : {battle::UnitId{7}, battle::UnitId{8}})
    {
        auto& Unit = World.units.emplace_back();
        Unit.id = Id;
        Unit.regiment = {4};
        World.regiments[0].units.push_back(Id);
    }
    World.magic_effects = {{{1}, {4}, SpellKind::BookWolfWerewolf, 200}};

    TArray<FTarget> Targets;
    Collect(World, Targets);
    TestEqual(TEXT("A regular Werewolf roll labels the three transformed figures"), Targets.Num(), 3);
    for (const battle::UnitId Id : {battle::UnitId{2}, battle::UnitId{3}, battle::UnitId{7}})
    {
        TestTrue(TEXT("A transformed figure has an individual label"),
            Targets.ContainsByPredicate([Id](const FTarget& Target) { return Target.Unit == Id; }));
    }
    TestFalse(TEXT("The untransformed member has no Werewolf label"),
        Targets.ContainsByPredicate([](const FTarget& Target) { return Target.Unit == battle::UnitId{8}; }));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentSpellStatusLayoutTest, "RegimentBattle.Presentation.SpellStatuses.Layout",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentSpellStatusLayoutTest::RunTest(const FString&)
{
    using RegimentSpellStatuses::PlaceLabel;
    constexpr double ViewWidth = 1280.;
    constexpr double Top = 78.;
    constexpr double Bottom = 600.;
    const FVector2D Size(125., 21.);
    const FVector2D Anchor(4., 250.);

    FBox2D Upper;
    if (TestTrue(TEXT("A regular anchor has space for a label"), PlaceLabel(Anchor, Size, ViewWidth, Top, Bottom, {}, Upper)))
    {
        TestTrue(TEXT("A label prefers the space above an unblocked anchor"), Upper.Max.Y <= Anchor.Y);
        TestTrue(TEXT("A label near the left edge stays in the viewport"), Upper.Min.X >= 0. && Upper.Max.X <= ViewWidth);
    }

    const FVector2D NearTop(640., 100.);
    FBox2D Below;
    if (TestTrue(TEXT("A label remains visible just below the top HUD"), PlaceLabel(NearTop, Size, ViewWidth, Top, Bottom, {}, Below)))
    {
        TestTrue(TEXT("The label moves below its anchor when the upper space is clipped"), Below.Min.Y >= NearTop.Y && Below.Max.Y <= Bottom);
        FBox2D Next;
        if (TestTrue(TEXT("A coincident anchor can place another label"), PlaceLabel(NearTop, Size, ViewWidth, Top, Bottom, {&Below, 1}, Next)))
            TestTrue(TEXT("Coincident labels occupy separate visible rows"), Next.Min.Y >= Below.Max.Y && Next.Max.Y <= Bottom);
    }

    FBox2D Clipped;
    TestFalse(TEXT("A viewport with no available space does not emit a clipped label"),
        PlaceLabel(NearTop, Size, ViewWidth, Top, Top + 10., {}, Clipped));
    return !HasAnyErrors();
}

#endif
