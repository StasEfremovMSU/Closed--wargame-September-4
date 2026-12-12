#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "RegimentMissionAuthoring.h"
#include "Rendering/RenderingCommon.h"
#include "SRegimentHistoricalIllustrations.h"

namespace
{
bool ValidPlate(const FHistoricalPlate& Plate)
{
    if (Plate.Triangles.Num() < 60 || Plate.Triangles.Num() % 3 != 0 ||
        Plate.Vertices.IsEmpty() || uint32(Plate.Vertices.Num() - 1) > TNumericLimits<SlateIndex>::Max())
        return false;
    for (const auto& Vertex : Plate.Vertices)
        if (Vertex.Position.ContainsNaN())
            return false;
    for (const uint32 Index : Plate.Triangles)
        if (Index >= uint32(Plate.Vertices.Num()))
            return false;
    return true;
}

bool ExportPlates(const FHistoricalBriefingIllustrations& Art, const FString& Path)
{
    constexpr int32 Width = FHistoricalPlate::Width;
    constexpr int32 Height = FHistoricalPlate::Height;
    constexpr int32 Gap = 8;
    FString Svg = FString::Printf(TEXT("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 %d %d\">")
        TEXT("<defs><clipPath id=\"plate\"><rect width=\"%d\" height=\"%d\"/></clipPath></defs>"),
        2 * Width + Gap, Height, Width, Height);
    const auto Append = [&Svg](const FHistoricalPlate& Plate, int32 X)
    {
        Svg.Appendf(TEXT("<g transform=\"translate(%d 0)\"><g clip-path=\"url(#plate)\">"), X);
        for (int32 I = 0; I + 2 < Plate.Triangles.Num(); I += 3)
        {
            const auto& A = Plate.Vertices[Plate.Triangles[I]];
            const auto& B = Plate.Vertices[Plate.Triangles[I + 1]];
            const auto& C = Plate.Vertices[Plate.Triangles[I + 2]];
            Svg.Appendf(TEXT("<polygon fill=\"#%02x%02x%02x\" points=\"%.2f,%.2f %.2f,%.2f %.2f,%.2f\"/>"),
                uint32(A.Ink.R), uint32(A.Ink.G), uint32(A.Ink.B),
                A.Position.X, A.Position.Y, B.Position.X, B.Position.Y, C.Position.X, C.Position.Y);
        }
        Svg += TEXT("</g></g>");
    };
    Append(Art.Plan, 0);
    Append(Art.Panorama, Width + Gap);
    Svg += TEXT("</svg>");
    return FFileHelper::SaveStringToFile(Svg, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentHistoricalIllustrationsTest,
    "RegimentBattle.Presentation.HistoricalIllustrations",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentHistoricalIllustrationsTest::RunTest(const FString&)
{
    FString PreviewPath;
    FParse::Value(FCommandLine::Get(), TEXT("HistoricalPlatePreview="), PreviewPath);
    int32 HistoricalCount = 0;
    TArray<FHistoricalPlate> Plans;
    TArray<FHistoricalPlate> Panoramas;
    for (const auto& Item : RegimentMissionPresets::BuiltIns())
    {
        if (!Item.bHistorical)
            continue;
        ++HistoricalCount;
        FMissionPreset Preset;
        if (!TestTrue(Item.Name + TEXT(" loads"), RegimentMissionPresets::LoadBuiltIn(Item.Id, Preset)))
            continue;
        FText Error;
        const auto Preview = BuildMissionAuthoringPreview(Preset, Error);
        if (!TestTrue(Item.Name + TEXT(" has illustration data"), Preview.IsSet()))
            continue;
        auto Art = DrawHistoricalBriefing(*Preview);
        if (!TestTrue(Item.Name + TEXT(" has two renderable plates"),
            ValidPlate(Art.Plan) && ValidPlate(Art.Panorama)))
            continue;
        if (!PreviewPath.IsEmpty() && Preset.Terrain == battle::MarchTerrain::Waterloo &&
            TestTrue(TEXT("Exported Waterloo illustration geometry"), ExportPlates(Art, PreviewPath)))
            PreviewPath.Reset();
        TestTrue(Item.Name + TEXT(" has distinct compositions"), Art.Plan.Vertices != Art.Panorama.Vertices);
        TestFalse(Item.Name + TEXT(" reuses another historical scenario's plan"),
            Plans.ContainsByPredicate([&Art](const FHistoricalPlate& Other)
            {
                return Other.Vertices == Art.Plan.Vertices;
            }));
        Plans.Add(MoveTemp(Art.Plan));
        TestFalse(Item.Name + TEXT(" reuses another battle's panorama"),
            Panoramas.ContainsByPredicate([&Art](const FHistoricalPlate& Other)
            {
                return Other.Vertices == Art.Panorama.Vertices;
            }));
        Panoramas.Add(MoveTemp(Art.Panorama));
    }
    TestTrue(TEXT("The test walks the historical catalogue"), HistoricalCount > 1);
    TestTrue(TEXT("Any requested illustration export was written"), PreviewPath.IsEmpty());

    // Independent terrain and deployment inputs exercise both sides of the spread.
    FMissionAuthoringPreview Field;
    Field.Field.width_m = 400;
    Field.Field.height_m = 300;
    Field.Terrain.Add({-180.f, -25.f, 180.f, 25.f, false, battle::TerrainFeature::River});
    const auto EmptyField = DrawHistoricalBriefing(Field);
    Field.Spawns.Add({0, 0, TEXT("Test regiment"), {}, {{-125.f, -50.f, 0.f}, 0.f}, {50.f, 10.f}});
    const auto WithFormation = DrawHistoricalBriefing(Field);
    Field.Spawns[0].Actual.position.x += 180.f;
    const auto MovedFormation = DrawHistoricalBriefing(Field);
    TestTrue(TEXT("Formation positions change the panorama"), WithFormation.Panorama.Vertices != MovedFormation.Panorama.Vertices);
    TestTrue(TEXT("The landscape plate depicts formations"), EmptyField.Panorama.Vertices != WithFormation.Panorama.Vertices);
    TestTrue(TEXT("The plan shows where formations deploy on shared terrain"),
        EmptyField.Plan.Vertices != WithFormation.Plan.Vertices && WithFormation.Plan.Vertices != MovedFormation.Plan.Vertices);
    Field.Terrain.Reset();
    const auto WithoutRiver = DrawHistoricalBriefing(Field);
    TestTrue(TEXT("The plan and panorama respond to terrain features"),
        WithoutRiver.Plan.Vertices != MovedFormation.Plan.Vertices &&
        WithoutRiver.Panorama.Vertices != MovedFormation.Panorama.Vertices);
    return true;
}
#endif
