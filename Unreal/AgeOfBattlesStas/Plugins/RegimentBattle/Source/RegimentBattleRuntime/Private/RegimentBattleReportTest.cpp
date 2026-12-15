#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "RegimentBattleReport.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Layout/ArrangedChildren.h"
#include "Layout/Children.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RegimentStepWorker.h"
#include "SRegimentBattleResults.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

THIRD_PARTY_INCLUDES_START
#include "battle/MarchMission.h"
#include "battle/Magic.h"
#include "battle/PersonalContribution.h"
#include "battle/Terrain.h"
#include "battle/World.h"
THIRD_PARTY_INCLUDES_END

namespace
{
TSharedPtr<SWidget> FindVisibleCaption(const TSharedRef<SWidget>& Widget, const TCHAR* Caption, bool bButton)
{
    if (!Widget->GetVisibility().IsVisible())
        return nullptr;
    if (bButton && Widget->GetType() == FName(TEXT("SButton")) &&
        FindVisibleCaption(Widget, Caption, false))
        return Widget;
    if (!bButton && Widget->GetType() == FName(TEXT("STextBlock")) &&
        StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString() == Caption)
        return Widget;
    if (auto* Children = Widget->GetChildren())
        for (int32 Index = 0; Index < Children->Num(); ++Index)
            if (auto Found = FindVisibleCaption(Children->GetChildAt(Index), Caption, bButton))
                return Found;
    return nullptr;
}

TOptional<FSlateRect> FindArrangedBounds(const FArrangedWidget& Widget, TFunctionRef<bool(const SWidget&)> Matches)
{
    if (Matches(Widget.Widget.Get()))
        return Widget.Geometry.GetLayoutBoundingRect();
    FArrangedChildren Children(EVisibility::Visible);
    Widget.Widget->ArrangeChildren(Widget.Geometry, Children);
    for (int32 Index = 0; Index < Children.Num(); ++Index)
        if (const auto Found = FindArrangedBounds(Children[Index], Matches))
            return Found;
    return {};
}

bool CapturePersonalStory(const TSharedRef<SWidget>& Results, const FString& Path)
{
    auto& Slate = FSlateApplication::Get();
    const auto Window = SNew(SWindow).ClientSize(FVector2D(1100, 720)).SizingRule(ESizingRule::FixedSize)
        .UseOSWindowBorder(false).CreateTitleBar(false)[Results];
    Slate.AddWindow(Window, false);
    TArray<FColor> Pixels;
    FIntVector Size;
    const bool bCaptured = Slate.TakeScreenshot(Window, Pixels, Size);
    Slate.RequestDestroyWindow(Window);
    if (!bCaptured || Size.X < 1 || Size.Y < 1 || Pixels.Num() != Size.X * Size.Y)
        return false;
    for (auto& Pixel : Pixels)
        Pixel.A = 255;
    TArray64<uint8> Png;
    FImageUtils::PNGCompressImageArray(Size.X, Size.Y, Pixels, Png);
    return !Png.IsEmpty() && FFileHelper::SaveArrayToFile(Png, *Path);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentBattleReportTest,
    "RegimentBattle.Results.ScoreboardAndLocalStatistics",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentBattleReportTest::RunTest(const FString& Parameters)
{
    battle::World World;
    World.regiments.resize(2);
    World.regiments[0].id = {1};
    World.regiments[0].name = "First battalion";
    World.regiments[1].id = {87};
    World.regiments[1].name = "Second battalion";
    World.regiments[1].team = 1;
    World.units.resize(5);
    for (int32 Index = 0; Index < 5; ++Index)
        World.units[Index].id = {uint64(Index + 1)};
    World.units[0].regiment = World.units[1].regiment = {1};
    World.units[2].regiment = World.units[3].regiment = {87};

    FRegimentBattleReportAccumulator Observe(World);
    TestFalse(TEXT("Running battles have no report"), Observe.Finish(World).IsSet());
    World.tick = 240;
    World.units[0].alive = World.units[2].alive = World.units[4].alive = false;
    World.regiments[1].panic = true;
    World.events = {
        {{1}, 239, battle::EventKind::Died, {1}, {3}},
        {{2}, 239, battle::EventKind::Died, {1}, {3}},
        {{3}, 239, battle::EventKind::Died, {4}, {1}},
        {{4}, 239, battle::EventKind::Died, {2}, {5}},
        {{5}, 239, battle::EventKind::Hit, {2}, {4}}
    };
    Observe.Observe(World);
    Observe.Observe(World);
    World.outcome = battle::BattleOutcome::Victory;
    World.winner_team = 0;
    const auto Report = Observe.Finish(World);
    if (!TestTrue(TEXT("A finished battle produces a debrief"), Report.IsSet()))
        return false;
    TestFalse(TEXT("The same battle can finish only once"), Observe.Finish(World).IsSet());
    TestEqual(TEXT("Both battalions and the independent staff appear"), Report->Rows.Num(), 3);
    TestEqual(TEXT("Starting strength includes independent headquarters"), Report->Sides[0].Starting, 3);
    TestEqual(TEXT("Confirmed deaths reduce side strength"), Report->Sides[0].Fallen(), 2);
    TestEqual(TEXT("Both friendly fire and hostile fire cause losses"), Report->Sides[0].Living, 1);
    TestEqual(TEXT("Duplicate deaths and friendly fire do not award hostile eliminations"), Report->Sides[0].Eliminated, 1);
    TestEqual(TEXT("Both sides get credit on simultaneous fatal attacks"), Report->Sides[1].Eliminated, 1);
    TestEqual(TEXT("Panic only counts living figures"), Report->Sides[1].Panicked, 1);
    TestEqual(TEXT("Elapsed time comes from simulation ticks"), Report->ElapsedSeconds, uint64(12));

    FRegimentPlayerStats Stats;
    Stats.Record(*Report, 0);
    TestEqual(TEXT("One completed win"), Stats.Completed(), uint64(1));
    TestEqual(TEXT("Player victory count"), Stats.Victories, uint64(1));
    TestEqual(TEXT("Player-side statistics contain only the player's army"), Stats.Eliminated, uint64(1));
    TestEqual(TEXT("Player losses include the headquarters"), Stats.Fallen, uint64(2));
    const FString Path = FPaths::ProjectIntermediateDir() /
        (TEXT("RegimentBattleStats-") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".txt"));
    TestTrue(TEXT("Saves local totals"), Stats.Save(Path));
    FRegimentPlayerStats Loaded;
    Loaded.Load(Path);
    TestEqual(TEXT("Loads the same completed count"), Loaded.Completed(), uint64(1));
    TestEqual(TEXT("Loads simulated seconds"), Loaded.ElapsedSeconds, uint64(12));
    TestEqual(TEXT("Loads losses"), Loaded.Fallen, uint64(2));
    auto& Files = IFileManager::Get();
    Files.Delete(*Path);
    Files.Delete(*(Path + TEXT(".bak")));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentBattleCombatMomentsTest,
    "RegimentBattle.Results.Debrief.CombatMoments",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentBattleCombatMomentsTest::RunTest(const FString&)
{
    battle::World World;
    World.regiments.resize(2);
    World.regiments[0].id = {1};
    World.regiments[0].name = "Forward battalion";
    World.regiments[0].units = {{1}};
    World.regiments[1].id = {87};
    World.regiments[1].name = "Rear battalion";
    World.regiments[1].team = 1;
    World.regiments[1].units = {{2}};
    World.units.resize(2);
    World.units[0].id = {1};
    World.units[0].regiment = {1};
    World.units[1].id = {2};
    World.units[1].regiment = {87};
    FRegimentBattleReportAccumulator Accumulator(World);

    World.tick = 40;
    World.events = {{{1}, 40, battle::EventKind::Hit, {1}, {2}, {87}, 10.f, "melee attack"}};
    Accumulator.Observe(World);
    World.tick = 80;
    World.regiments[1].panic = true;
    World.events = {{{2}, 80, battle::EventKind::OrderChanged, {}, {}, {87}, 0.f,
        "panic: attacked from the rear"}};
    Accumulator.Observe(World);
    Accumulator.Observe(World);
    World.tick = 163;
    World.regiments[1].units.clear();
    World.units[1].alive = false;
    World.events = {{{3}, 163, battle::EventKind::OrderChanged, {}, {}, {87}, 0.f,
        "rout: fled off the battlefield"}};
    World.outcome = battle::BattleOutcome::Victory;
    World.winner_team = 0;

    const auto Report = Accumulator.Finish(World);
    if (!TestTrue(TEXT("A finished battle has a report"), Report.IsSet()) ||
        !TestEqual(TEXT("The debrief shows two turning points and the outcome"), Report->Moments.Num(), 3))
        return false;
    TestTrue(TEXT("An early panic matters more than routine damage"),
        Report->Moments[0].Kind == ERegimentBattleMomentKind::Panic);
    TestEqual(TEXT("The panic retains its original simulation tick"), Report->Moments[0].Tick, battle::Tick(80));
    TestTrue(TEXT("The panic identifies the affected battalion"),
        Report->Moments[0].Description.ToString().Contains(TEXT("Rear battalion")));
    TestTrue(TEXT("The final rout survives the finishing tick"),
        Report->Moments[1].Kind == ERegimentBattleMomentKind::Rout);
    TestEqual(TEXT("The rout and finish retain the same tick"), Report->Moments[1].Tick, battle::Tick(163));
    TestTrue(TEXT("The outcome follows events at the same tick"),
        Report->Moments[2].Kind == ERegimentBattleMomentKind::BattleEnded);
    TestEqual(TEXT("The final entry is timed"), Report->Moments[2].Tick, battle::Tick(163));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentBattleMissionMomentsTest,
    "RegimentBattle.Results.Debrief.MissionMoments",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentBattleMissionMomentsTest::RunTest(const FString&)
{
    battle::World World;
    FRegimentBattleReportAccumulator Accumulator(World);
    World.tick = 240;
    World.outcome = battle::BattleOutcome::Victory;
    World.winner_team = 0;
    const auto Report = Accumulator.Finish(World, {battle::Tick(142), battle::Tick(38)});
    if (!TestTrue(TEXT("A finished mission has a report"), Report.IsSet()) ||
        !TestEqual(TEXT("Both observed objective milestones appear"), Report->Moments.Num(), 3))
        return false;
    TestTrue(TEXT("Mission milestones use chronological order"),
        Report->Moments[0].Kind == ERegimentBattleMomentKind::ReserveContact &&
        Report->Moments[1].Kind == ERegimentBattleMomentKind::CrestControl);
    TestEqual(TEXT("Reserve contact retains its actual tick"), Report->Moments[0].Tick, battle::Tick(38));
    TestEqual(TEXT("Crest control retains its actual tick"), Report->Moments[1].Tick, battle::Tick(142));

    FRegimentBattleReportAccumulator SparseBattle(battle::World{});
    const auto SparseReport = SparseBattle.Finish(World);
    return TestTrue(TEXT("An uneventful battle never invents turning points"),
        SparseReport && SparseReport->Moments.Num() == 1 &&
        SparseReport->Moments[0].Kind == ERegimentBattleMomentKind::BattleEnded) && !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPersonalStoryTest,
    "RegimentBattle.Results.PersonalStoryIsPrimary",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPersonalStoryTest::RunTest(const FString&)
{
    using EEvent = battle::EventKind;
    battle::World World;
    auto& Blue = World.regiments.emplace_back();
    Blue.id = {1};
    Blue.name = "Северный пехотный полк";
    Blue.units = {{1}, {2}, {3}, {4}};
    auto& Red = World.regiments.emplace_back();
    Red.id = {2};
    Red.name = "Рубежная стража";
    Red.team = 1;
    Red.units = {{5}, {6}, {7}};
    World.regiments.emplace_back().id = {3};
    World.regiments.back().name = "Арьергард";
    for (uint64 Id = 1; Id <= 7; ++Id)
    {
        auto& Unit = World.units.emplace_back();
        Unit.id = {Id};
        Unit.regiment = {Id <= 4 ? uint64(1) : uint64(2)};
    }
    World.units[1].name = "Матвей Леснин";
    World.units[0].name = "Данила Ветров";
    World.officers = {{.id = {1}, .unit = {1}, .role = 1}, {.id = {2}, .unit = {2}, .role = 2}};

    FRegimentBattleReportAccumulator Played(World);
    FRegimentBattleReportAccumulator Unplayed(World);
    const auto Publish = [&](const battle::PersonalContribution& Contribution)
    {
        Played.Observe(World, &Contribution);
        Unplayed.Observe(World);
    };
    const auto AdvanceThrough = [&](battle::Tick LastTick)
    {
        World.events.clear();
        while (World.tick < LastTick)
        {
            ++World.tick;
            Publish({World.controlled, {}});
        }
    };
    World.tick = 160;
    World.events = {{{1}, 159, EEvent::AttackLaunched, {2}, {5}}}; // Before the player enters.
    Publish({});

    ++World.tick;
    World.controlled = {2};
    World.units[4].alive = false;
    World.events = {
        {{2}, 160, EEvent::ControlChanged, {}, {2}, {1}, 0.f, "player acquired control"},
        {.id = {3}, .tick = 161, .kind = EEvent::Died, .source = {2}, .target = {5}, .cause = {1}},
        {{4}, 160, EEvent::AttackLaunched, {2}, {6}, {2}, 0.f, "shot", 163},
        {{5}, 161, EEvent::Parried, {2}, {7}, {1}},
        {{6}, 161, EEvent::OrderChanged, {}, {}, {1}, 0.f, "rallied: hold and reform ranks"}
    };
    const battle::PersonalContribution First{{2}, {{1}}};
    Publish(First);
    Publish(First);
    AdvanceThrough(162);

    ++World.tick;
    World.controlled = {1};
    World.units[5].alive = World.units[6].alive = false;
    World.units[2].regiment = {3};
    World.events = {
        {{7}, 162, EEvent::ControlChanged, {}, {2}, {1}, 0.f, "returning to formation"},
        {{8}, 162, EEvent::ControlChanged, {}, {1}, {1}, 0.f, "player acquired control"},
        {{9}, 162, EEvent::OfficerOrder, {1}, {}, {1}},
        {{10}, 162, EEvent::CommandRejected, {1}, {}, {1}},
        {.id = {11}, .tick = 163, .kind = EEvent::Died, .source = {2}, .target = {6}, .cause = {4}},
        {{12}, 163, EEvent::Died, {3}, {7}, {2}}
    };
    Publish({{1}, {}});
    AdvanceThrough(1959);

    ++World.tick;
    World.controlled = {2};
    World.units[3].alive = false;
    World.events = {
        {{13}, 1959, EEvent::ControlChanged, {}, {1}, {1}, 0.f, "returning to formation"},
        {{14}, 1959, EEvent::ControlChanged, {}, {2}, {1}, 0.f, "player acquired control"},
        {{15}, 1959, EEvent::AttackLaunched, {2}, {4}, {1}, 0.f, "melee", 1960},
        {{16}, 1960, EEvent::StandardRecovered, {2}, {}, {1}},
        {.id = {17}, .tick = 1960, .kind = EEvent::Died, .source = {2}, .target = {4}, .regiment = {1}, .cause = {15}}
    };
    Publish({{2}, {}});
    AdvanceThrough(2089);

    ++World.tick;
    World.controlled = {}; // Control was removed by the final-tick death.
    World.units[1].alive = false;
    World.events = {
        {{18}, 2090, EEvent::ControlChanged, {}, {2}, {1}, 0.f, "controlled unit died"},
        {{19}, 2090, EEvent::Died, {6}, {2}, {1}},
    };
    Publish(First);
    World.outcome = battle::BattleOutcome::Victory;
    World.winner_team = 0;
    auto PlayedReport = Played.Finish(World);
    const auto UnplayedReport = Unplayed.Finish(World);
    if (!PlayedReport || !UnplayedReport)
        return false;
    if (!TestEqual(TEXT("Each played figure has exactly one card"), PlayedReport->PersonalCards.Num(), 2))
        return false;
    const auto& Commander = PlayedReport->PersonalCards[0];
    const auto& Officer = PlayedReport->PersonalCards[1];
    TestTrue(TEXT("Cards retain first-control order"), Commander.Unit.value == 2 && Officer.Unit.value == 1);
    TestEqual(TEXT("Legacy role alone does not determine the current regiment commander"),
        Commander.Role.ToString(), FString(TEXT("Командир полка")));
    TestEqual(TEXT("The other officer has a separate role"), Officer.Role.ToString(), FString(TEXT("Офицер")));
    TestEqual(TEXT("Repeated intervals and the final possession tick accumulate"), Commander.PlayedTicks, battle::Tick(133));
    TestEqual(TEXT("The duration of the other figure stays separate"), Officer.PlayedTicks, battle::Tick(1797));
    TestEqual(TEXT("Only the player-launched hostile kill counts, even after switching"), Commander.EnemyDefeats, 1);
    TestEqual(TEXT("An AI ally killing an enemy does not credit the selected officer"), Officer.EnemyDefeats, 0);
    TestEqual(TEXT("Parries credit the actual defender"), Commander.Parries, 1);
    TestEqual(TEXT("A repeated observation cannot duplicate a panic save"), Commander.PanicSaves, 2);
    TestEqual(TEXT("A rally and a panic prevention are recorded separately"), Commander.Rallies, 1);
    TestEqual(TEXT("The second possession can contribute a recovered standard"), Commander.StandardsRecovered, 1);
    TestEqual(TEXT("A rejected order does not count"), Officer.VoiceOrders, 1);
    TestTrue(TEXT("The casualty on the final tick is visible and receives an episode"),
        Commander.bAliveAtEnd == TOptional<bool>(false) && Commander.Episodes.Last().Kind == ERegimentPersonalMoment::Death);
    TestEqual(TEXT("Transferred survivors still belong to their original cohort"), Commander.CohortSurvivors, 2);
    TestEqual(TEXT("The original cohort remains the denominator"), Commander.CohortSize, 4);
    TestEqual(TEXT("Personal episodes are bounded"), Commander.Episodes.Num(), 3);

    PlayedReport->Mission = FText::FromString(TEXT("Последний рубеж"));
    PlayedReport->SideNames[0] = FText::FromString(TEXT("Северные полки"));
    PlayedReport->SideNames[1] = FText::FromString(TEXT("Рубежная стража"));
    const auto Passive = MakeRegimentBattleDebrief(*UnplayedReport, {}, {});
    TestTrue(TEXT("Battles without possession open on the original scoreboard"),
        FindVisibleCaption(Passive, TEXT("Подразделение"), false).IsValid());
    TestFalse(TEXT("Battles without possession do not show personal navigation"),
        FindVisibleCaption(Passive, TEXT("Ваш вклад в сражение"), true).IsValid());

    const auto Results = MakeRegimentBattleDebrief(*PlayedReport, {}, {});
    PlayedReport.Reset();
    Results->SlatePrepass(1.f);
    const FVector2D Viewport(1100.0, 720.0);
    const FArrangedWidget Root(Results, FGeometry::MakeRoot(Viewport, FSlateLayoutTransform()));
    const auto CheckBounds = [&](const TCHAR* Name, const TOptional<FSlateRect>& Bounds)
    {
        if (!TestTrue(FString::Printf(TEXT("'%s' is arranged"), Name), Bounds.IsSet()))
            return;
        const auto& Rect = *Bounds;
        const FString Measured = FString::Printf(TEXT("'%s' bounds at 1100×720: %.1f,%.1f to %.1f,%.1f"),
            Name, Rect.Left, Rect.Top, Rect.Right, Rect.Bottom);
        AddInfo(Measured);
        TestTrue(Measured, Rect.Right > Rect.Left && Rect.Bottom > Rect.Top &&
            Rect.Left >= -1.f && Rect.Top >= -1.f && Rect.Right <= Viewport.X + 1.f && Rect.Bottom <= Viewport.Y + 1.f);
    };
    for (const TCHAR* Caption : {TEXT("Ваш вклад в сражение"), TEXT("Общие итоги"), TEXT("Сыграть снова"), TEXT("К сценарию")})
    {
        const auto Button = FindVisibleCaption(Results, Caption, true);
        CheckBounds(Caption, FindArrangedBounds(Root, [&](const SWidget& Widget) { return &Widget == Button.Get(); }));
    }
    CheckBounds(TEXT("Прокрутка карточек"), FindArrangedBounds(Root,
        [](const SWidget& Widget) { return Widget.GetType() == FName(TEXT("SScrollBox")); }));
    FString ScreenshotPath;
    if (FParse::Value(FCommandLine::Get(), TEXT("RegimentStoryScreenshot="), ScreenshotPath))
        TestTrue(TEXT("The real personal results window is captured"), CapturePersonalStory(Results, ScreenshotPath));
    TestTrue(TEXT("A battle with possession opens the personal story"),
        FindVisibleCaption(Results, TEXT("Ваш вклад в сражение"), true).IsValid());
    TestFalse(TEXT("The scoreboard is hidden on the initial personal tab"),
        FindVisibleCaption(Results, TEXT("Подразделение"), false).IsValid());
    TestTrue(TEXT("Two credited panic saves earn the battle distinction"),
        FindVisibleCaption(Results, TEXT("«Несокрушимый»"), false).IsValid());
    TestTrue(TEXT("The confirmed fatal casualty appears on the card"),
        FindVisibleCaption(Results, TEXT("Пал в бою"), false).IsValid());
    const auto General = FindVisibleCaption(Results, TEXT("Общие итоги"), true);
    if (TestTrue(TEXT("General results remain available after possession"), General.IsValid()))
    {
        StaticCastSharedPtr<SButton>(General)->SimulateClick();
        TestTrue(TEXT("General results show the original scoreboard"),
            FindVisibleCaption(Results, TEXT("Подразделение"), false).IsValid());
        const auto Personal = FindVisibleCaption(Results, TEXT("Ваш вклад в сражение"), true);
        if (TestTrue(TEXT("The personal page is still available"), Personal.IsValid()))
        {
            StaticCastSharedPtr<SButton>(Personal)->SimulateClick();
            TestFalse(TEXT("Returning to the personal page hides the scoreboard"),
                FindVisibleCaption(Results, TEXT("Подразделение"), false).IsValid());
        }
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPersonalObjectiveTest,
    "RegimentBattle.Results.PersonalObjectiveRequiresPresence",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPersonalObjectiveTest::RunTest(const FString&)
{
    const auto Terrain = battle::MarchTerrain::StirlingBridge;
    const auto Crossings = battle::MarchCrossingsFor(Terrain);
    if (!TestFalse(TEXT("The crossing map has a playable bridge"), Crossings.empty()))
        return false;
    const auto Cross = Crossings.front();
    const float Bank = battle::MarchCrossingBankX(Terrain);
    battle::World World;
    World.units.resize(2);
    auto& Actor = World.units[0];
    auto& Opponent = World.units[1];
    Actor.id = World.controlled = {1};
    Opponent.id = {2};
    Opponent.independent_team = 1;
    const battle::PersonalContribution Contribution{{1}, {}};
    FRegimentBattleReportAccumulator Bridge(World, {ERegimentPersonalObjective::Crossing, Bank, Cross.y, Cross.half_width});
    for (World.tick = 1; World.tick <= 129; ++World.tick)
    {
        Actor.pose.position = {World.tick <= 40 || (World.tick >= 102 && World.tick < 110) ? Bank + 1.f : 0.f,
            Cross.y, 0.f};
        Opponent.pose.position = {World.tick <= 61 ? 0.f : -Bank - 1.f, Cross.y, 0.f};
        Bridge.Observe(World, &Contribution);
    }
    World.outcome = battle::BattleOutcome::Draw;
    const auto BridgeReport = Bridge.Finish(World);
    if (!BridgeReport || !TestEqual(TEXT("One figure played on the bridge map"), BridgeReport->PersonalCards.Num(), 1))
        return false;
    TestEqual(TEXT("Only the complete uncontested interval between bridge checks counts"),
        BridgeReport->PersonalCards[0].ObjectiveTicks, battle::Tick(20));

    World.tick = 0;
    World.scenario.hill = battle::MarchHill(battle::MarchTerrain::Hill);
    if (!World.scenario.hill)
        return false;
    const auto Crest = battle::HillObjectiveCrest(*World.scenario.hill);
    if (!Crest)
        return false;
    FRegimentBattleReportAccumulator Hill(World, {ERegimentPersonalObjective::Crest});
    for (World.tick = 1; World.tick <= 60; ++World.tick)
    {
        Actor.pose.position = Crest->center;
        if (World.tick > 40)
            Actor.pose.position.x += 2.f * Crest->radius_x_m;
        Hill.Observe(World, &Contribution, World.tick > 20);
    }
    const auto HillReport = Hill.Finish(World);
    if (!HillReport || !TestEqual(TEXT("One figure played on the crest map"), HillReport->PersonalCards.Num(), 1))
        return false;
    TestEqual(TEXT("Crest credit requires presence and mission control on the same tick"),
        HillReport->PersonalCards[0].ObjectiveTicks, battle::Tick(20));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPersonalMagicTest,
    "RegimentBattle.Results.PersonalMageSpells",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPersonalMagicTest::RunTest(const FString&)
{
    using EEvent = battle::EventKind;
    using ESpell = battle::SpellKind;
    battle::World World;
    World.units.resize(2);
    World.units[0].id = {1};
    World.units[1].id = {2};
    World.officers = {
        {.id = {1}, .unit = {1}, .magic_school = battle::MagicSchool::Grave},
        {.id = {2}, .unit = {2}, .magic_school = battle::MagicSchool::Time}
    };
    auto& Spell = World.magic_casts.emplace_back();
    Spell.caster = {1};
    Spell.spell = ESpell::BookGraveWingedDemon;
    FRegimentBattleReportAccumulator Observe(World);
    const auto Publish = [&](battle::Tick Tick, battle::UnitId Actor)
    {
        World.tick = Tick;
        World.controlled = Actor;
        const battle::PersonalContribution Contribution{Actor, {}};
        Observe.Observe(World, &Contribution);
    };

    Spell.automatic = true;
    Spell.due_tick = 20;
    Publish(1, {});
    World.events = {{{1}, 1, EEvent::ControlChanged, {}, {1}, {}, 0.f, "player acquired control"}};
    Publish(2, {1});
    Spell.due_tick = 0;
    Spell.automatic = false;
    World.events = {{{2}, 83, EEvent::SpellResolved, {1}, {}, {}, 0.f, "spell succeeded", 20, true}};
    Publish(83, {1});

    // A manually started demon cast can land after the player changes figures.
    Spell.due_tick = 103;
    World.events.clear();
    Publish(84, {1});
    World.events = {
        {{3}, 103, EEvent::ControlChanged, {}, {1}, {}, 0.f, "returned to group command"},
        {{4}, 103, EEvent::ControlChanged, {}, {2}, {}, 0.f, "player acquired control"}
    };
    Publish(104, {2});
    Spell.due_tick = 0;
    World.events = {{{5}, 166, EEvent::SpellResolved, {1}, {}, {}, 0.f, "spell succeeded", 103, true}};
    Publish(166, {2});

    // An instant, successful Time Rift has a resolution event without a pending cast.
    World.magic_casts.push_back({.caster = {2}, .spell = ESpell::BookTimeRift});
    World.events = {{{6}, 167, EEvent::SpellResolved, {2}, {}, {}, 0.f, "spell succeeded", 167, true}};
    Publish(167, {2});
    World.outcome = battle::BattleOutcome::Draw;
    const auto Report = Observe.Finish(World);
    if (!Report || !TestEqual(TEXT("Two mages have cards"), Report->PersonalCards.Num(), 2))
        return false;
    TestEqual(TEXT("An AI-started spell earns no credit, and a delayed player spell stays with its caster"),
        Report->PersonalCards[0].SuccessfulSpells, 1);
    TestEqual(TEXT("An instant player spell counts even with no windup"), Report->PersonalCards[1].SuccessfulSpells, 1);
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPersonalFirstTickDeathTest,
    "RegimentBattle.Results.PersonalFirstTickPreservesRank",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPersonalFirstTickDeathTest::RunTest(const FString&)
{
    using EEvent = battle::EventKind;
    battle::World World;
    World.tick = 14;
    auto& Regiment = World.regiments.emplace_back();
    Regiment.id = {1};
    Regiment.units = {{1}, {2}};
    World.units.resize(2);
    for (uint64 Id = 1; Id <= 2; ++Id)
    {
        World.units[Id - 1].id = {Id};
        World.units[Id - 1].regiment = {1};
    }
    World.units[0].name = "Артём Луговой";
    World.officers = {{.id = {1}, .unit = {1}, .role = 2}, {.id = {2}, .unit = {2}, .role = 1}};
    FRegimentBattleReportAccumulator Observe(World);
    const battle::CommandEnvelope Acquire[] = {
        {.tick = 14, .sequence = 1, .command = {.kind = battle::CommandKind::AcquireControl, .unit = {1}}}
    };
    FRegimentBattleReportAccumulator Rejected(World);
    Rejected.PreparePossession(World, Acquire);
    auto RejectedWorld = World;
    ++RejectedWorld.tick;
    RejectedWorld.outcome = battle::BattleOutcome::Draw;
    RejectedWorld.events = {{{1}, 14, EEvent::CommandRejected, {1}}};
    const battle::PersonalContribution NoPossession;
    Rejected.Observe(RejectedWorld, &NoPossession);
    const auto RejectedReport = Rejected.Finish(RejectedWorld);
    TestTrue(TEXT("A rejected acquisition never creates a card"), RejectedReport && RejectedReport->PersonalCards.IsEmpty());

    Observe.PreparePossession(World, Acquire);
    World.tick = 15;
    World.units[0].alive = false;
    Regiment.units = {{2}};
    World.events = {
        {{1}, 14, EEvent::ControlChanged, {}, {1}, {1}, 0.f, "player acquired control"},
        {{2}, 15, EEvent::ControlChanged, {}, {1}, {1}, 0.f, "controlled unit died"},
        {{3}, 15, EEvent::Died, {}, {1}, {1}}
    };
    World.outcome = battle::BattleOutcome::Draw;
    const battle::PersonalContribution Contribution{{1}, {}};
    Observe.Observe(World, &Contribution);
    const auto Report = Observe.Finish(World);
    if (!Report || !TestEqual(TEXT("An officer lost on the first step of possession still has one card"),
        Report->PersonalCards.Num(), 1))
        return false;
    const auto& Card = Report->PersonalCards[0];
    TestEqual(TEXT("The role belongs to the officer at acquisition, before succession"),
        Card.Role.ToString(), FString(TEXT("Командир полка")));
    TestEqual(TEXT("The identity remains that of the original officer"), Card.Name.ToString(), FString(TEXT("Артём Луговой")));
    TestTrue(TEXT("The loss is still shown"), Card.bAliveAtEnd == TOptional<bool>(false));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPersonalCircleNameTest,
    "RegimentBattle.Results.PersonalMagicCircleNames",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPersonalCircleNameTest::RunTest(const FString&)
{
    struct FRing
    {
        battle::MagicSchool School;
        const TCHAR* Name;
    };
    constexpr FRing Rings[] = {
        {battle::MagicSchool::Fire, TEXT("Кольцо Власти")},
        {battle::MagicSchool::Grave, TEXT("Кольцо Смерти")}
    };
    for (const auto& Ring : Rings)
    {
        battle::World World;
        auto& Regiment = World.regiments.emplace_back();
        Regiment.id = {1};
        Regiment.formation.shape = battle::FormationShape::Circle;
        Regiment.initial_count = 5;
        World.scenario.regiments.push_back(Regiment);
        for (uint64 Id = 1; Id <= 5; ++Id)
        {
            Regiment.units.push_back({Id});
            auto& Member = World.units.emplace_back();
            Member.id = {Id};
            Member.regiment = {1};
            Member.name = Id == 1 ? "Вера Струна" : "";
            World.scenario.units.push_back(Member);
            World.officers.push_back({.id = {Id}, .unit = {Id}, .role = 1, .magic_school = Ring.School, .magic_circle = true});
        }
        World.scenario.officers = World.officers;
        World.controlled = {1};
        World.tick = 1;
        World.outcome = battle::BattleOutcome::Draw;
        const battle::PersonalContribution Contribution{{1}, {}};
        FRegimentBattleReportAccumulator Intact(World);
        Intact.Observe(World, &Contribution);
        const auto IntactReport = Intact.Finish(World);
        if (!IntactReport || !TestEqual(TEXT("An intact ring has a card"), IntactReport->PersonalCards.Num(), 1))
            return false;
        TestEqual(TEXT("A member of an intact ring uses the same ring name as the battle HUD"),
            IntactReport->PersonalCards[0].Name.ToString(), FString(Ring.Name));

        // A broken authored ring leaves its surviving mages detached.
        World.units.back().alive = false;
        Regiment.units.clear();
        for (auto& Member : World.units)
            if (Member.alive)
                Member.regiment = {};
        FRegimentBattleReportAccumulator Broken(World);
        Broken.Observe(World, &Contribution);
        const auto BrokenReport = Broken.Finish(World);
        if (!BrokenReport || !TestEqual(TEXT("A member of a dissolved ring still has a card"), BrokenReport->PersonalCards.Num(), 1))
            return false;
        const auto& Card = BrokenReport->PersonalCards[0];
        TestEqual(TEXT("A member of a dissolved ring goes by the mage's own name"),
            Card.Name.ToString(), FString(TEXT("Вера Струна")));
        TestEqual(TEXT("A dissolved ring is identified as broken"),
            Card.Role.ToString(), FString(TEXT("Кольцо разомкнуто")));
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentPersonalStepPathsTest,
    "RegimentBattle.Results.PersonalContributionStepPaths",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentPersonalStepPathsTest::RunTest(const FString&)
{
    using ECommand = battle::CommandKind;
    battle::Scenario Scenario;
    for (uint64 Team = 0; Team < 2; ++Team)
    {
        auto& Regiment = Scenario.regiments.emplace_back();
        Regiment.id = {Team + 1};
        Regiment.team = int32(Team);
        Regiment.pose = {{Team == 0 ? -30.f : 30.f, 0.f, 0.f}, Team == 0 ? 0.f : battle::Pi};
        for (uint64 Member = 1; Member <= 2; ++Member)
        {
            auto& Unit = Scenario.units.emplace_back();
            Unit.id = {Team * 2 + Member};
            Unit.regiment = Regiment.id;
            Unit.pose = Regiment.pose;
        }
    }
    Scenario.units[0].name = "Артём Луговой";
    Scenario.units[1].name = "Вера Струна";
    Scenario.officers = {{.id = {1}, .unit = {1}, .role = 1}, {.id = {2}, .unit = {2}, .role = 2}};
    const auto Initial = battle::CreateWorld(Scenario, 42);
    if (!TestTrue(TEXT("The two-sided fixture initializes in BattleCore"), bool(Initial)))
        return false;

    struct FInput
    {
        TOptional<ECommand> Command;
        battle::UnitId Target;
        uint64 Controlled;
    };
    const FInput Inputs[] = {
        {ECommand::AcquireControl, {2}, 2}, {{}, {}, 2},
        {ECommand::AcquireControl, {1}, 1}, {ECommand::ReleaseControl, {1}, 0},
        {ECommand::AcquireControl, {2}, 2}, {{}, {}, 2}
    };
    struct FPath
    {
        const TCHAR* Label;
        bool bWorker;
        bool bCapture;
    };
    const FPath Paths[] = {
        {TEXT("Synchronous"), false, false}, {TEXT("Capture"), false, true},
        {TEXT("Worker"), true, false}, {TEXT("Worker with capture"), true, true}
    };
    const battle::FlatNavigationService Navigation;
    TOptional<FRegimentBattleReport> Synchronous;
    for (const FPath& Path : Paths)
    {
        auto World = Initial.value;
        FRegimentBattleReportAccumulator Observe(World);
        // The default capture records its audit in memory. Step needs no output path or flush.
        FRegimentCommandCapture Capture;
        auto Worker = Path.bWorker ? MakeUnique<FRegimentStepWorker>() : nullptr;
        battle::PersonalContribution Contribution;
        for (const FInput& Input : Inputs)
        {
            const battle::Tick Before = World.tick;
            std::vector<battle::CommandEnvelope> Commands;
            if (Input.Command)
                Commands.push_back({Before, Before + 1, {.kind = *Input.Command, .unit = Input.Target}});
            Observe.PreparePossession(World, Commands);
            bool bStepped;
            if (Worker)
            {
                Worker->Start(World, Commands, {}, Navigation, false, Path.bCapture ? &Capture : nullptr, true);
                const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                while (!Worker->Ready() && std::chrono::steady_clock::now() < Deadline)
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                if (!TestTrue(FString::Printf(TEXT("%s completed within two seconds"), Path.Label), Worker->Ready()))
                    return false;
                TestEqual(TEXT("The published world advances only when the worker commits"), World.tick, Before);
                bStepped = Worker->Commit(World, &Contribution);
            }
            else if (Path.bCapture)
                bStepped = Capture.Step(World, Commands, {}, Navigation, nullptr, &Contribution);
            else
                bStepped = bool(battle::StepWithPersonalContribution(World, Commands, {}, Navigation, Contribution));
            if (!TestTrue(FString::Printf(TEXT("%s completed a valid step"), Path.Label), bStepped))
                return false;
            TestEqual(TEXT("Exactly one simulated tick was published"), World.tick, Before + 1);
            TestEqual(TEXT("Published telemetry follows the actual possession command"), Contribution.controlled.value, Input.Controlled);
            Observe.Observe(World, &Contribution);
        }
        // Close the debrief after the fixed input sequence, independently of the battle outcome rules.
        World.outcome = battle::BattleOutcome::Draw;
        auto Outcome = Observe.Finish(World);
        if (!Outcome || !TestEqual(FString::Printf(TEXT("%s produces two personal cards"), Path.Label),
            Outcome->PersonalCards.Num(), 2))
            return false;
        const auto& Cards = Outcome->PersonalCards;
        if (!Synchronous)
        {
            TestEqual(TEXT("The first card is the figure possessed first"), Cards[0].Unit.value, uint64(2));
            TestEqual(TEXT("The switch creates a separate card"), Cards[1].Unit.value, uint64(1));
            TestEqual(TEXT("The repeated session contributes four ticks"), Cards[0].PlayedTicks, battle::Tick(4));
            TestEqual(TEXT("The release tick belongs to neither figure"), Cards[1].PlayedTicks, battle::Tick(1));
            Synchronous = MoveTemp(Outcome);
            continue;
        }
        for (int32 Index = 0; Index < Cards.Num(); ++Index)
        {
            const auto& Reference = Synchronous->PersonalCards[Index];
            TestTrue(FString::Printf(TEXT("%s card %d matches synchronous identity and played ticks"), Path.Label, Index),
                Cards[Index].Unit == Reference.Unit && Cards[Index].Name.EqualTo(Reference.Name) &&
                Cards[Index].Role.EqualTo(Reference.Role) && Cards[Index].PlayedTicks == Reference.PlayedTicks);
        }
    }
    return !HasAnyErrors();
}

#endif
