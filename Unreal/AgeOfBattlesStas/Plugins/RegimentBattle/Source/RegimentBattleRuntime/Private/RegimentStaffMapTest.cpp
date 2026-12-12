#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "SRegimentMissionDeploymentMap.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentStaffMapBrushTest, "RegimentBattle.StaffMap.Brush",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentStaffMapBrushTest::RunTest(const FString& Parameters)
{
    using enum battle::TerrainFeature;
    FMissionPreset Draft;
    Draft.Field.width_m = 100;
    Draft.Field.height_m = 80;
    Draft.Terrain = battle::MarchTerrain::River;
    FStaffMapEdits Edits(Draft);
    TestFalse(TEXT("Rejects a non-finite endpoint"), Edits.Paint(Forest, {0, 0},
        {std::numeric_limits<double>::infinity(), 14}));
    TestFalse(TEXT("Requires two metres after clipping"), Edits.Paint(Forest, {49, 5}, {58, 15}));
    TestFalse(TEXT("A historical river cannot be erased"), Edits.Erase({0, 0}));
    if (!TestTrue(TEXT("A backward drag clips to the field"), Edits.Paint(Forest, {55, 45}, {35, 29})))
        return false;
    const battle::Obstacle Area = Draft.PaintedTerrain[0];
    TestTrue(TEXT("The resulting rectangle has map coordinates"), Area == battle::Obstacle{35, 29, 50, 40, false, Forest});
    TestTrue(TEXT("An overlapping brush stroke becomes the top layer"), Edits.Paint(Marsh, {40, 35}, {46, 39}));
    TestTrue(TEXT("The eraser targets the latest area under the pointer"), Edits.Erase({42, 37}));
    TestEqual(TEXT("The earlier area's footprint remains"), Draft.PaintedTerrain.Num(), 1);
    TestTrue(TEXT("Undo restores the erased area"), Edits.Undo());
    TestEqual(TEXT("Both layers are now present"), Draft.PaintedTerrain.Num(), 2);
    Draft.bReadOnlyPreset = true;
    TestFalse(TEXT("Built-in authorship forbids changing the map"), Edits.Paint(Road, {0, 0}, {10, 10}));
    TestFalse(TEXT("Built-in authorship forbids erasing"), Edits.Erase({42, 37}));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentStaffMapMoveTest, "RegimentBattle.StaffMap.Move",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentStaffMapMoveTest::RunTest(const FString& Parameters)
{
    FMissionPreset Draft;
    Draft.Field.width_m = 100;
    Draft.Field.height_m = 80;
    uint64 Revision = 0;
    FStaffMapEdits Edits(Draft, &Revision);
    TestTrue(TEXT("Moves an enabled regiment"), Edits.MoveRegiment(0, {-80, 14}));
    TestEqual(TEXT("Sets horizontal start inside the deployment bound"), Draft.Roster[0].StartX.value_or(0), -46.f);
    TestEqual(TEXT("Stores vertical start"), Draft.Roster[0].StartY.value_or(0), 14.f);
    TestTrue(TEXT("Undo restores the previous implicit coordinates"), Edits.Undo());
    TestFalse(TEXT("An automatic start has no explicit X"), Draft.Roster[0].StartX.has_value());
    TestFalse(TEXT("An automatic start has no explicit Y"), Draft.Roster[0].StartY.has_value());

    TestTrue(TEXT("Another move creates an undo entry"), Edits.MoveRegiment(0, {20, 10}));
    Draft.Roster[0].StartY = 30.f;
    TestFalse(TEXT("Undo preserves an external edit to the coordinates"), Edits.Undo());
    TestEqual(TEXT("The external coordinate survives"), Draft.Roster[0].StartY.value_or(0), 30.f);
    TestTrue(TEXT("A move in the old draft can be undone only in that draft"), Edits.MoveRegiment(0, {20, 10}));
    const auto ReplacedDraft = Draft;
    ++Revision;
    Draft = ReplacedDraft;
    TestFalse(TEXT("Undo cannot modify a reloaded copy with the same identity and coordinates"), Edits.Undo());
    TestEqual(TEXT("The replacement coordinates survive"), Draft.Roster[0].StartY.value_or(0), 10.f);
    return true;
}

#endif
