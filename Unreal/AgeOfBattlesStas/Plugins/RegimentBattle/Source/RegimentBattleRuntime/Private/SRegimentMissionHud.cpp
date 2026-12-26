#include "SRegimentMissionHud.h"
#include "RegimentBrand.h"
#include "RegimentAudioSettings.h"
#include "RegimentEraCatalog.h"
#include "RegimentFigureEquipment.h"
#include "RegimentGameModules.h"
#include "RegimentHistoricalCampaign.h"
#include "RegimentLanGame.h"
#include "Engine/World.h"
#include "RegimentMissionScenario.h"
#include "RegimentMissionTutorial.h"
#include "SRegimentHistoricalIllustrations.h"
#include "SRegimentMissionDeploymentMap.h"
#include "StaffCommanderPanel.h"
#include "battle/Combat.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateDynamicImageBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/CompositeFont.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "HAL/PlatformProcess.h"
#include "InputCoreTypes.h"
#include "Internationalization/Regex.h"
#include "Misc/Char.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "RegimentBattlePlayback.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#include <algorithm>

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

#define LOCTEXT_NAMESPACE "RegimentMissionHud"

namespace MissionHudSlate
{
const FLinearColor Ink = FLinearColor(FColor::FromHex(TEXT("F7F3EB")));
const FLinearColor Muted = FLinearColor(FColor::FromHex(TEXT("B9C4CC")));
const FLinearColor Brass = FLinearColor(FColor::FromHex(TEXT("F0C98E")));
const FLinearColor ControlTint = FLinearColor(FColor::FromHex(TEXT("293745")));
const FLinearColor SelectedTint = FLinearColor(FColor::FromHex(TEXT("725634")));
const FLinearColor Blue = FLinearColor(FColor::FromHex(TEXT("84CDFA")));
const FLinearColor Orange = FLinearColor(FColor::FromHex(TEXT("FDB589")));
const FLinearColor Edge = FLinearColor(FColor::FromHex(TEXT("475562")));
const FLinearColor AtlasAccent = FLinearColor(FColor::FromHex(TEXT("D8B988")));
const FLinearColor AtlasSurface = FLinearColor(FColor::FromHex(TEXT("1A2835")));
const FLinearColor AtlasSelected = FLinearColor(FColor::FromHex(TEXT("413827")));
const FLinearColor CampaignTint(FColor::FromHex(TEXT("573A2A")));
const FLinearColor TrainingAccent(FColor::FromHex(TEXT("B6E8D7")));
const FSlateRoundedBoxBrush CampaignPlate(CampaignTint, 9.f, FLinearColor(FColor::FromHex(TEXT("876547"))), 1.f);
const FSlateRoundedBoxBrush Panel(FLinearColor(FColor::FromHex(TEXT("121B24F0"))), 12.f, Edge, 1.f);
const FSlateRoundedBoxBrush RosterRow(FLinearColor(FColor::FromHex(TEXT("202D38"))), 3.f);
const FSlateRoundedBoxBrush AtlasBriefing(AtlasSurface, 3.f, Edge, 1.f);
const FSlateColorBrush SetupBackdrop(FLinearColor(0.f, 0.f, 0.f, .26f));
const FSlateColorBrush ModuleBackdrop(FLinearColor(FColor::FromHex(TEXT("080F17C4"))));
const FSlateColorBrush MenuFallback(FLinearColor(FColor::FromHex(TEXT("101923"))));

enum class EWaterlooFrame { FullImage, Library, Tutorial };
constexpr TCHAR WaterlooAtlasFilename[] = TEXT("AtlasWaterloo.png");

const FSlateBrush* BackgroundArt(const TCHAR* Filename, EWaterlooFrame Frame = EWaterlooFrame::FullImage)
{
    const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Battle/UI") / Filename);
    if (!FPaths::FileExists(Path))
        return &MenuFallback;

    struct FCachedArtwork
    {
        TSharedPtr<FSlateDynamicImageBrush> Texture;
        TMap<EWaterlooFrame, TUniquePtr<FSlateBrush>> Frames;
    };
    static TMap<FString, FCachedArtwork> Art;
    auto& Artwork = Art.FindOrAdd(Path);
    const FVector2f AtlasSize(1086.f, 1448.f);
    if (!Artwork.Texture)
    {
        const FVector2f ImageSize = FCString::Strcmp(Filename, WaterlooAtlasFilename) == 0
            ? AtlasSize : FVector2f(1672.f, 941.f);
        Artwork.Texture = MakeShared<FSlateDynamicImageBrush>(FName(*Path), ImageSize);
    }
    if (Frame == EWaterlooFrame::FullImage)
        return Artwork.Texture.Get();

    auto& Brush = Artwork.Frames.FindOrAdd(Frame);
    if (!Brush)
    {
        // Keep one dynamic resource owner and give each frame its own size and UVs.
        Brush = MakeUnique<FSlateBrush>(*Artwork.Texture);
        const FBox2f Pixels = Frame == EWaterlooFrame::Tutorial
            ? FBox2f(FVector2f(0.f, 280.f), FVector2f(1086.f, 718.f))
            : FBox2f(FVector2f(0.f, 724.f), AtlasSize);
        Brush->SetImageSize(Pixels.GetSize());
        Brush->SetUVRegion(FBox2f(Pixels.Min / AtlasSize, Pixels.Max / AtlasSize));
    }
    return Brush.Get();
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentMenuArtworkTest, "RegimentBattle.Menu.Artwork",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRegimentMenuArtworkTest::RunTest(const FString& Parameters)
{
    const FSlateBrush* Tutorial = BackgroundArt(TEXT("AtlasWaterloo.png"), EWaterlooFrame::Tutorial);
    const FSlateBrush* Library = BackgroundArt(TEXT("AtlasWaterloo.png"), EWaterlooFrame::Library);
    const FBox2f TutorialUV = Tutorial->GetUVRegion();
    const FBox2f LibraryUV = Library->GetUVRegion();
    TestTrue(TEXT("The tutorial uses only the top scene, centered on the troops"),
        TutorialUV.bIsValid && TutorialUV.Min.Equals(FVector2f(0.f, 280.f / 1448.f))
        && TutorialUV.Max.Equals(FVector2f(1.f, 718.f / 1448.f)));
    TestTrue(TEXT("The historical library uses only the bottom scene"),
        LibraryUV.bIsValid && LibraryUV.Min.Equals(FVector2f(0.f, .5f))
        && LibraryUV.Max.Equals(FVector2f(1.f, 1.f)));
    TestTrue(TEXT("The tutorial preserves the cropped image proportions"),
        FVector2f(Tutorial->GetImageSize()) == FVector2f(1086.f, 438.f));
    TestTrue(TEXT("The library preserves the full scene proportions"),
        FVector2f(Library->GetImageSize()) == FVector2f(1086.f, 724.f));
    TestTrue(TEXT("Atlas frames have separate cached brushes sharing the source texture"),
        Tutorial != Library && Tutorial->GetResourceName() == Library->GetResourceName()
        && Tutorial == BackgroundArt(TEXT("AtlasWaterloo.png"), EWaterlooFrame::Tutorial)
        && Library == BackgroundArt(TEXT("AtlasWaterloo.png"), EWaterlooFrame::Library));

    for (const TCHAR* Filename : {TEXT("Battlefront.png"), TEXT("CampaignTable.png")})
    {
        const FSlateBrush* Background = BackgroundArt(Filename);
        const FBox2f UV = Background->GetUVRegion();
        TestTrue(Filename, FVector2f(Background->GetImageSize()) == FVector2f(1672.f, 941.f) && !UV.bIsValid);
    }
    TestTrue(TEXT("Missing images use the existing fallback"),
        BackgroundArt(TEXT("MissingArtworkTest.png"), EWaterlooFrame::Tutorial) == &MenuFallback);
    return true;
}
#endif

TSharedRef<SWidget> MakeBackground(const TCHAR* Filename, TAttribute<EVisibility> Visibility,
    EWaterlooFrame Frame = EWaterlooFrame::FullImage)
{
    return SNew(SScaleBox)
        .Clipping(EWidgetClipping::ClipToBounds)
        .Visibility(Visibility)
        .Stretch(EStretch::ScaleToFill)
        [
            SNew(SImage).Image(BackgroundArt(Filename, Frame))
        ];
}

constexpr float EnabledWidth = 58.f;
constexpr float NameWidth = 128.f;
constexpr float ProfileWidth = 355.f;
constexpr float CountWidth = 107.f;
constexpr float TotalWidth = 76.f;
constexpr float RosterGroupWidth = 92.f;
constexpr float ColumnGap = 10.f;
constexpr float PresetControlHeight = 36.f;
constexpr float EditorWidth = 1360.f;
constexpr float DeploymentNumberWidth = 88.f;
constexpr float GroupWidth = 110.f;
constexpr float CoordinateWidth = 145.f;
constexpr float AutoPositionWidth = 122.f;

const FButtonStyle& ControlStyle()
{
    static const FButtonStyle Style = FButtonStyle(FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button"))
        .SetNormal(FSlateRoundedBoxBrush(FLinearColor::White * 0.80f, 8.f))
        .SetHovered(FSlateRoundedBoxBrush(FLinearColor::White, 8.f))
        .SetPressed(FSlateRoundedBoxBrush(FLinearColor::White * 0.65f, 8.f))
        .SetNormalPadding(FMargin(0))
        .SetPressedPadding(FMargin(0, 1, 0, 0));
    return Style;
}

const FSpinBoxStyle& NumberStyle()
{
    static const FSpinBoxStyle Style = FSpinBoxStyle(FCoreStyle::Get().GetWidgetStyle<FSpinBoxStyle>("SpinBox"))
        .SetBackgroundBrush(FSlateRoundedBoxBrush(FLinearColor(FColor::FromHex(TEXT("121B24"))), 3.f, Edge, 1.f))
        .SetHoveredBackgroundBrush(FSlateRoundedBoxBrush(FLinearColor(FColor::FromHex(TEXT("121B24"))), 3.f, Brass, 1.f))
        .SetActiveBackgroundBrush(FSlateRoundedBoxBrush(FLinearColor(FColor::FromHex(TEXT("121B24"))), 3.f, Brass, 1.f))
        .SetForegroundColor(FSlateColor(Ink));
    return Style;
}

const FEditableTextBoxStyle& PresetNameStyle()
{
    static const FEditableTextBoxStyle Style =
        FEditableTextBoxStyle(FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox"))
        .SetBackgroundImageNormal(NumberStyle().BackgroundBrush)
        .SetBackgroundImageHovered(NumberStyle().HoveredBackgroundBrush)
        .SetBackgroundImageFocused(NumberStyle().ActiveBackgroundBrush)
        .SetBackgroundColor(FSlateColor(FLinearColor::White))
        .SetForegroundColor(FSlateColor(Ink))
        .SetFocusedForegroundColor(FSlateColor(Ink));
    return Style;
}

const FButtonStyle& AtlasRowStyle()
{
    static const FButtonStyle Style = FButtonStyle(ControlStyle())
        .SetNormal(FSlateRoundedBoxBrush(FLinearColor::White, 5.f))
        .SetHovered(FSlateRoundedBoxBrush(FLinearColor::White, 5.f, AtlasAccent, 1.f))
        .SetPressed(FSlateRoundedBoxBrush(FLinearColor::White * .85f, 5.f, AtlasAccent, 1.f));
    return Style;
}

const FSearchBoxStyle& AtlasSearchStyle()
{
    static const FSearchBoxStyle Style =
        FSearchBoxStyle(FCoreStyle::Get().GetWidgetStyle<FSearchBoxStyle>("SearchBox"))
        .SetTextBoxStyle(FEditableTextBoxStyle(PresetNameStyle())
            .SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 15))
            .SetPadding(FMargin(8, 6)));
    return Style;
}

const FComboButtonStyle& FactionPickerStyle()
{
    static const FComboButtonStyle Style = FComboButtonStyle(FCoreStyle::Get().GetWidgetStyle<FComboButtonStyle>("ComboButton"))
        .SetButtonStyle(ControlStyle())
        .SetMenuBorderBrush(Panel);
    return Style;
}
TSharedRef<SWidget> MakeFactionPicker(const FText& Label, const FSlateColor& Color,
    TAttribute<FText> Value, FOnGetContent Menu, TAttribute<bool> Enabled = true)
{
    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
        [
            SNew(STextBlock)
            .Text(Label)
            .ColorAndOpacity(Color)
            .Font(FCoreStyle::GetDefaultFontStyle("Bold", 17))
        ]
        + SVerticalBox::Slot().AutoHeight()
        [
            SNew(SBox).WidthOverride(305.f).HeightOverride(PresetControlHeight)
            [
                SNew(SComboButton)
                .ComboButtonStyle(&FactionPickerStyle())
                .ButtonColorAndOpacity(FSlateColor(ControlTint))
                .ContentPadding(FMargin(10, 3))
                .ForegroundColor(FSlateColor(Ink))
                .IsEnabled(Enabled)
                .ToolTipText(Label)
                .OnGetMenuContent(Menu)
                .ButtonContent()
                [
                    SNew(STextBlock)
                    .Text(Value)
                    .ColorAndOpacity(FSlateColor(Ink))
                    .Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
                    .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                ]
            ]
        ];
}

FText TerrainName(battle::MarchTerrain Terrain)
{
    using battle::MarchTerrain;
    switch (Terrain)
    {
        case MarchTerrain::River: return LOCTEXT("River", "Река");
        case MarchTerrain::OpenField: return LOCTEXT("OpenField", "Открытое поле");
        case MarchTerrain::Hill: return LOCTEXT("Hill", "Холм");
        case MarchTerrain::Waterloo: return LOCTEXT("WaterlooTerrain", "Ватерлоо");
        case MarchTerrain::Sekigahara: return LOCTEXT("SekigaharaTerrain", "Сэкигахара");
        case MarchTerrain::Agincourt: return LOCTEXT("AgincourtTerrain", "Азенкур");
        case MarchTerrain::Pavia: return LOCTEXT("PaviaTerrain", "Павия");
        case MarchTerrain::Poltava: return LOCTEXT("PoltavaTerrain", "Полтава");
        case MarchTerrain::Nagashino: return LOCTEXT("NagashinoTerrain", "Нагасино");
        case MarchTerrain::Gaugamela: return LOCTEXT("GaugamelaTerrain", "Гавгамелы");
        case MarchTerrain::Zama: return LOCTEXT("ZamaTerrain", "Зама");
        case MarchTerrain::Kalka: return LOCTEXT("KalkaTerrain", "Калка");
        case MarchTerrain::Dorylaeum: return LOCTEXT("DorylaeumTerrain", "Дорилей");
        case MarchTerrain::Grunwald: return LOCTEXT("GrunwaldTerrain", "Грюнвальд");
        case MarchTerrain::Crecy: return LOCTEXT("CrecyTerrain", "Креси");
        case MarchTerrain::Breitenfeld: return LOCTEXT("BreitenfeldTerrain", "Брейтенфельд");
        case MarchTerrain::Lutzen: return LOCTEXT("LutzenTerrain", "Лютцен");
        case MarchTerrain::Kawanakajima: return LOCTEXT("KawanakajimaTerrain", "Каванакадзима");
        case MarchTerrain::Narva: return LOCTEXT("NarvaTerrain", "Нарва");
        case MarchTerrain::Lesnaya: return LOCTEXT("LesnayaTerrain", "Лесная");
        case MarchTerrain::Austerlitz: return LOCTEXT("AusterlitzTerrain", "Аустерлиц");
        case MarchTerrain::Borodino: return LOCTEXT("BorodinoTerrain", "Бородино");
        case MarchTerrain::Thermopylae: return LOCTEXT("ThermopylaeTerrain", "Фермопилы");
        case MarchTerrain::Issus: return LOCTEXT("IssusTerrain", "Исс");
        case MarchTerrain::Alesia: return LOCTEXT("AlesiaTerrain", "Алезия");
        case MarchTerrain::Chaeronea: return LOCTEXT("ChaeroneaTerrain", "Херонея");
        case MarchTerrain::Hydaspes: return LOCTEXT("HydaspesTerrain", "Гидасп");
        case MarchTerrain::Granicus: return LOCTEXT("GranicusTerrain", "Граник");
        case MarchTerrain::Fraustadt: return LOCTEXT("FraustadtTerrain", "Фрауштадт");
        case MarchTerrain::Kliszow: return LOCTEXT("KliszowTerrain", "Клишов");
        case MarchTerrain::Bouvines: return LOCTEXT("BouvinesTerrain", "Бувин");
        case MarchTerrain::Hastings: return LOCTEXT("HastingsTerrain", "Гастингс");
        case MarchTerrain::Patay: return LOCTEXT("PatayTerrain", "Пате");
        case MarchTerrain::Bosworth: return LOCTEXT("BosworthTerrain", "Босворт");
        case MarchTerrain::Castillon: return LOCTEXT("CastillonTerrain", "Кастийон");
        case MarchTerrain::Jena: return LOCTEXT("JenaTerrain", "Йена");
        case MarchTerrain::Marengo: return LOCTEXT("MarengoTerrain", "Маренго");
        case MarchTerrain::Wachau: return LOCTEXT("WachauTerrain", "Вахау");
        case MarchTerrain::Nordlingen: return LOCTEXT("NordlingenTerrain", "Нёрдлинген");
        case MarchTerrain::Rocroi: return LOCTEXT("RocroiTerrain", "Рокруа");
        case MarchTerrain::Mikatagahara: return LOCTEXT("MikatagaharaTerrain", "Микатагахара");
        case MarchTerrain::Okehazama: return LOCTEXT("OkehazamaTerrain", "Окэхадзама");
        case MarchTerrain::StoneWalls: return LOCTEXT("StoneWalls", "Каменные стены");
        case MarchTerrain::AntiqueFortress: return LOCTEXT("AntiqueFortressTerrain", "Античная крепость");
        case MarchTerrain::Palaepaphos: return LOCTEXT("PalaepaphosTerrain", "Палайпафос · Марчелло");
        case MarchTerrain::EasternDaykan: return RegimentUiText::ForLanguage(
            LOCTEXT("EasternDaykanTerrain", "Каменный Рубеж"),
            LOCTEXT("EasternDaykanTerrainEnglish", "Stonewatch"));
        case MarchTerrain::ThirdOutpost: return LOCTEXT("ThirdOutpostTerrain", "Третья застава");
        case MarchTerrain::StirlingBridge: return LOCTEXT("StirlingBridge", "Стерлингский мост");
        case MarchTerrain::Cannae: return LOCTEXT("CannaeBanks", "Берег Ауфида");
        case MarchTerrain::Peipus: return LOCTEXT("PeipusShore", "Чудское озеро");
    }
    return FText::GetEmpty();
}

TSharedRef<SWidget> Readout(TAttribute<FText> Value)
{
    return SNew(STextBlock)
        .Text(Value)
        .ColorAndOpacity(Ink)
        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 17))
        .AutoWrapText(true);
}

FText GoalName(EMissionGoal Goal)
{
    switch (Goal)
    {
        case EMissionGoal::Crossing:
            return LOCTEXT("CrossingObjective", "Переправа");
        case EMissionGoal::ReserveExercise:
            return LOCTEXT("ReserveObjective", "Ввод резерва");
        case EMissionGoal::HillHold:
            return LOCTEXT("HillHoldObjective", "Удержать высоту");
        case EMissionGoal::HillDefense:
            return LOCTEXT("HillDefenseObjective", "Оборона гребня");
        case EMissionGoal::Breakthrough:
            return LOCTEXT("BreakthroughObjective", "Прорыв пехоты");
        default:
            return LOCTEXT("EliminateObjective", "Разгром");
    }
}

FText GoalDescription(EMissionGoal Goal)
{
    switch (Goal)
    {
        case EMissionGoal::Crossing:
            return LOCTEXT("CrossingDescription", "Проведите заданное число полков через переправу за отведённое время. Для этой цели нужна карта с рекой.");
        case EMissionGoal::ReserveExercise:
            return LOCTEXT("ReserveDescription", "Введите резерв в бой, пока у передового полка осталось не меньше половины состава.");
        case EMissionGoal::HillHold:
            return FText::Format(LOCTEXT("HillHoldDescription",
                "На карте «Холм» удерживайте вершину {0} секунд подряд. Нужна хотя бы половина исходного состава одного синего полка в строю, включая командный состав. Вражеский боец в строю сбрасывает отсчёт."),
                MissionHillHoldSeconds);
        case EMissionGoal::HillDefense:
            return LOCTEXT("HillDefenseDescription", "Сохраните полк в строю на гребне до конца боя. Введите резерв, если первая линия ослабеет.");
        case EMissionGoal::Breakthrough:
            return LOCTEXT("BreakthroughDescription",
                "Выведите заданные пехотные полки к рубежу до истечения времени. В зоне должно быть не меньше половины исходного состава каждого полка в строю.");
        default:
            return LOCTEXT("EliminateDescription", "Сторона проигрывает, когда убиты или покинули поле не менее 98 % её исходного состава. По истечении времени побеждает сторона, у которой сохранилась большая доля исходного состава в полках без паники. При равенстве — ничья.");
    }
}

FText MissionInstruction(const FMissionPreset& Preset)
{
    const auto& Goal = Preset.Objective;
    switch (Goal.Goal)
    {
        case EMissionGoal::Eliminate:
            return FText::Format(LOCTEXT("TimedEliminateBrief",
                "Разгромите противника за {0} с. По истечении времени побеждает сторона, сохранившая боеспособной большую долю войск."), Goal.TimeLimitSeconds);
        case EMissionGoal::Crossing:
            if (Goal.CrossingTeam != 0)
                return FText::Format(LOCTEXT("DefendCrossingBrief", "Удержите переправу {0} с. Помешайте противнику провести через неё полки."), Goal.TimeLimitSeconds);
            return FText::Format(LOCTEXT("CrossingBrief", "Проведите полки через переправу. Требуется {0} полков за {1} с."), Goal.RequiredRegiments, Goal.TimeLimitSeconds);
        case EMissionGoal::Breakthrough:
            if (Goal.Breakthrough)
                return FText::Format(LOCTEXT("BreakthroughBrief",
                    "Выведите пехоту группы {0} к отмеченному рубежу за {1} с. Не менее половины исходного состава каждого из {2} полков должно войти в зону."),
                    Goal.Breakthrough->Group, Goal.TimeLimitSeconds, Goal.RequiredRegiments);
            break;
        case EMissionGoal::HillHold:
            return FText::Format(LOCTEXT("TimedHillHoldBrief", "За {0} с займите гребень и удерживайте его {1} с подряд хотя бы половиной исходного состава одного полка. Противник на гребне сбрасывает отсчёт."),
                Goal.TimeLimitSeconds, MissionHillHoldSeconds);
        case EMissionGoal::HillDefense:
            return FText::Format(LOCTEXT("HillDefenseBrief", "Удерживайте гребень {0} с. Сохраните там полк в строю, при необходимости смените его резервом."), Goal.TimeLimitSeconds);
        default:
            break;
    }
    return GoalDescription(Goal.Goal);
}

FText PlayerBriefing(const FMissionPreset& Preset)
{
    const auto* Era = RegimentEraCatalog::Find(FStringView(Preset.Era.Id));
    const auto* Faction = Era ? RegimentEraCatalog::FindFaction(*Era, FStringView(Preset.Era.BlueFaction)) : nullptr;
    if (!Faction)
        return LOCTEXT("BriefingBlue", "Вы командуете синими полками.");
    const FText Side = FText::FromString(Faction->Name);
    return FText::Format(LOCTEXT("PlayerBriefing", "Вы командуете синими · {0}"), Side);
}

FText OpeningBriefing(const FMissionPreset& Preset)
{
    if (Preset.StartsInBattle())
        return FText::GetEmpty();
    return LOCTEXT("MarchOpeningBrief", "Марш → уточнение приказов → бой. Задавайте маршруты с начала марша. После обнаружения противника движение приостановится.");
}

FText BriefingField(const FMissionPreset& Preset)
{
    return FText::Format(LOCTEXT("ScenarioTerrain", "Шаблон карты · {0} · {1} × {2} м"),
        TerrainName(Preset.Terrain), FText::AsNumber(Preset.Field.width_m), FText::AsNumber(Preset.Field.height_m));
}

FText BriefingStrength(const FMissionPreset& Preset)
{
    return FText::Format(LOCTEXT("ScenarioStrength", "Численность в игре · {0} фигур с командным составом"),
        FText::AsNumber(Preset.FigureTarget > 0 ? Preset.FigureTarget :
            MissionFigureCount(Preset, Preset.Era.IsSet())));
}

FText BriefingHistory(const FMissionPreset& Preset)
{
    if (!Preset.IsReadOnly())
        return FText::FromString(Preset.Briefing);

    // Source access dates are editorial notes. Leave the historical dates and narrative intact.
    static const FRegexPattern AccessDate(TEXT(
        "(?m)(?:^[\\t ]*|[\\t ]+)(?:Источники (?:сверены|просмотрены)|Источник свер[её]н) [^\\r\\n]*?\\.(?=\\s|$)"));
    FRegexMatcher Matches(AccessDate, Preset.Briefing);
    FString History;
    int32 Start = 0;
    while (Matches.FindNext())
    {
        History += Preset.Briefing.Mid(Start, Matches.GetMatchBeginning() - Start);
        Start = Matches.GetMatchEnding();
    }
    History += Preset.Briefing.Mid(Start);
    History.ReplaceInline(TEXT("\r"), TEXT(""));
    while (History.ReplaceInline(TEXT("\n\n\n"), TEXT("\n\n")) > 0) {}
    return FText::FromString(History.TrimStartAndEnd());
}

FText DaykanSiegeBriefing(const FMissionPreset& Preset)
{
    if (Preset.Terrain != battle::MarchTerrain::EasternDaykan || !Preset.StartsInBattle())
        return FText::GetEmpty();

    const auto Opening = MakeMissionOpening(Preset);
    auto Created = battle::CreateWorld(BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart), 42);
    if (!Created || !Created.value.scenario.fortress)
        return FText::GetEmpty();

    const auto& World = Created.value;
    const auto& Fortress = *World.scenario.fortress;
    const auto OuterDecks = battle::MarchAuxiliaryFortressDecks(Fortress);
    const auto OuterWall = std::ranges::find(OuterDecks, battle::MarchFortressDeckKind::Rampart,
        &battle::MarchFortressDeck::kind);
    if (OuterWall == OuterDecks.end())
        return FText::GetEmpty();

    const auto CountLadders = [&](bool bOuter)
    {
        return int32(std::ranges::count_if(World.siege_equipment, [bOuter](const auto& Device)
        {
            return Device.kind == battle::SiegeEquipmentKind::Ladder && Device.outer_landing.has_value() == bOuter;
        }));
    };
    const int32 Rams = int32(std::ranges::count(World.siege_equipment, battle::SiegeEquipmentKind::Ram,
        &battle::SiegeEquipmentState::kind));
    const FText WallHeights = FText::Format(LOCTEXT("DaykanWallHeights",
        "Боевой ход внешней стены · {0} м. Боевой ход цитадели · {1} м."),
        FText::AsNumber(OuterWall->center.z), FText::AsNumber(Fortress.walk_height));
    const FText Equipment = FText::Format(LOCTEXT("DaykanSiegeEquipment",
        "Осадные средства на старте · лестницы для внешней стены ({0}) и цитадели ({1}), тараны ({2}), башни ({3}), осадные щиты ({4})."),
        FText::AsNumber(CountLadders(true)), FText::AsNumber(CountLadders(false)), FText::AsNumber(Rams),
        FText::AsNumber(int32(World.siege_towers.size())), FText::AsNumber(int32(World.siege_mantlets.size())));
    return FText::Join(FText::FromString(TEXT("\n")), WallHeights, Equipment);
}

FText BuildBriefingHistory(const FMissionPreset& Preset)
{
    const FText History = BriefingHistory(Preset);
    const FText Siege = DaykanSiegeBriefing(Preset);
    if (Siege.IsEmpty())
        return History;
    if (History.IsEmpty())
        return Siege;
    return FText::Join(FText::FromString(TEXT("\n\n")), Siege, History);
}

TSharedRef<SWidget> MakeBriefingHistory(TAttribute<FText> Text)
{
    return SNew(STextBlock).Text(Text).ColorAndOpacity(Ink)
        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 18))
        .LineHeightPercentage(1.19f).AutoWrapText(true);
}

TSharedRef<SWidget> MakeBriefingMaps(const TOptional<FMissionAuthoringPreview>* Preview)
{
    const auto View = [Preview](FText Label, EMissionMapView Kind)
    {
        return SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(2, 0, 0, 4)
            [SNew(STextBlock).Text(Label).Font(FCoreStyle::GetDefaultFontStyle("Bold", 13)).ColorAndOpacity(AtlasAccent)]
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(SBox).HeightOverride(149.f)
                [
                    SNew(SBorder).Padding(0.f).BorderImage(&RosterRow)
                    [MakeMissionDeploymentMap(Preview, Kind)]
                ]
            ];
    };
    return SNew(SHorizontalBox)
        .Visibility_Lambda([Preview] { return Preview->IsSet() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
        + SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 8, 0)
        [View(LOCTEXT("BriefingTerrainMap", "Местность"), EMissionMapView::Terrain)]
        + SHorizontalBox::Slot().FillWidth(1.f)
        [View(LOCTEXT("BriefingDeploymentMap", "Стартовая расстановка"), EMissionMapView::Opening)];
}

TSharedRef<SWidget> MakeBriefingArt(const TOptional<FMissionAuthoringPreview>& Preview,
    bool bHistorical, bool bStacked = false)
{
    if (!bHistorical || !Preview)
        return MakeBriefingMaps(&Preview);

    auto Illustrations = DrawHistoricalBriefing(*Preview);
    const auto Captioned = [bStacked](FText Caption, FHistoricalPlate Plate)
    {
        return SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(2, 0, 0, 4)
            [SNew(STextBlock).Text(Caption).Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
                .ColorAndOpacity(AtlasAccent)]
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(SBox).HeightOverride(bStacked ? 174.f : 149.f)
                [MakeHistoricalPlate(MoveTemp(Plate))]
            ];
    };
    const auto Plan = Captioned(LOCTEXT("IllustratedBattlefield", "План поля"), MoveTemp(Illustrations.Plan));
    const auto Panorama = Captioned(LOCTEXT("IllustratedPositions", "Панорама позиций"), MoveTemp(Illustrations.Panorama));
    if (bStacked)
        return SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 0, 0, 12)[Plan]
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Panorama];

    return SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 8, 0)[Plan]
        + SHorizontalBox::Slot().FillWidth(1.f)[Panorama];
}

FText RegimentNumber(int32 RegimentIndex)
{
    return FText::AsNumber(MissionTeamSlot(RegimentIndex) + 1);
}

FText MarchTitle(EMissionHudStage Stage)
{
    switch (Stage)
    {
        case EMissionHudStage::EnemyFound:
            return LOCTEXT("EnemyFound", "Приказы на сближение");
        case EMissionHudStage::MarchWithOrders:
            return LOCTEXT("MarchWithOrders", "Сближение");
        default:
            return LOCTEXT("March", "Марш");
    }
}

FText MarchDetail(EMissionHudStage Stage)
{
    switch (Stage)
    {
        case EMissionHudStage::EnemyFound:
            return LOCTEXT("AwaitingWaypoint", "Пауза до назначения точки маршрута");
        case EMissionHudStage::MarchWithOrders:
            return LOCTEXT("OrdersInEffect", "Полки выполняют приказы. При контакте начнётся бой.");
        default:
            return LOCTEXT("InitialMarch", "Выберите полк и задайте маршрут на карте.");
    }
}

TSharedRef<SWidget> MakeText(TAttribute<FText> Text, int32 Size, TAttribute<FSlateColor> Color, bool bBold = false)
{
    return SNew(STextBlock)
        .Visibility(EVisibility::HitTestInvisible)
        .Font(FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size))
        .ColorAndOpacity(Color)
        .Text(Text);
}

TSharedRef<SWidget> MakeControl(TAttribute<FText> Label, FText Tooltip, float Width, float Height,
    TAttribute<FSlateColor> Tint, FOnClicked OnClick, bool bIsFocusable)
{
    return SNew(SBox)
        .Visibility(EVisibility::SelfHitTestInvisible)
        .WidthOverride(Width)
        .HeightOverride(Height)
        [
            SNew(SButton)
            .ButtonStyle(&ControlStyle())
            .ButtonColorAndOpacity(Tint)
            .ContentPadding(FMargin(10, 3))
            .HAlign(HAlign_Center)
            .VAlign(VAlign_Center)
            .IsFocusable(bIsFocusable)
            .ToolTipText(Tooltip)
            .OnClicked(OnClick)
            [
                MakeText(Label, 15, FSlateColor(Ink), true)
            ]
        ];
}

void ResetPlatformRow(FMissionRosterEntry& Entry, bool bCavalry)
{
    const FMissionRosterEntry Defaults;
    Entry.Platform = battle::BattlePlatform::None;
    Entry.PlatformCount = 0;
    Entry.FieldGunClass = battle::FieldGunClass::Heavy;
    Entry.bCavalry = bCavalry;
    Entry.FormationFiles = 0;
    Entry.bStartInWedge = false;
    Entry.Swords = Defaults.Swords;
    Entry.Archers = Defaults.Archers;
    Entry.Spearmen = Defaults.Spearmen;
    Entry.Mounted = Defaults.Mounted;
}

bool IsOrcSiegeBeast(battle::BattlePlatform Platform, const FRegimentEraFaction* Faction)
{
    return Platform == battle::BattlePlatform::Catapult && Faction && Faction->Id == TEXT("orcs");
}

bool AdaptRosterToFaction(FMissionRosterEntry& Entry, const FRegimentEraFaction* Faction)
{
    const FMissionRosterEntry Original = Entry;
    if (Entry.Platform != battle::BattlePlatform::None &&
        (!Faction || !RegimentEraCatalog::PlatformTroop(*Faction, Entry.Platform)))
        ResetPlatformRow(Entry, false);
    if (IsOrcSiegeBeast(Entry.Platform, Faction))
        Entry.PlatformCount = 1;
    if (!Faction || !Faction->MountedProfiles.Contains(Entry.MountedProfile))
        Entry.MountedProfile.Reset();
    if (!Faction || !RegimentEraCatalog::MountedTroop(*Faction, Entry.MountedClass))
        Entry.MountedClass = ERegimentMountClass::FactionDefault;
    if (!Faction || !RegimentEraCatalog::RangedTroop(*Faction, Entry.RangedClass))
        Entry.RangedClass = ERegimentRangedClass::FactionDefault;
    if (!Faction || !Faction->InfantryProfiles.Contains(Entry.InfantryProfile))
        Entry.InfantryProfile.Reset();
    if (Faction && Faction->Id == RegimentEraCatalog::BansrotFactionId)
    {
        if (Entry.bCavalry)
        {
            Entry.Swords = FMath::Min(Entry.Mounted, MissionMaxSwords);
            Entry.Spearmen = Entry.Mounted - Entry.Swords;
            Entry.Archers = 0;
            Entry.bCavalry = false;
            Entry.bStartInWedge = false;
        }
        if (Entry.InfantryProfile.IsEmpty())
            Entry.InfantryProfile = TEXT("bansrot_sword");
    }
    return Entry != Original;
}

bool HasPlatformChoices(const FRegimentEraFaction* Faction)
{
    return Faction && std::ranges::any_of(Faction->Platforms, [](const auto& Profile) { return Profile.IsSet(); });
}

TSharedRef<SWidget> MakeNumberInput(FMissionRosterEntry& Entry, int32 FMissionRosterEntry::*Member,
    int32 Maximum, const TAttribute<FText>& Tooltip, FSimpleDelegate OnEdit, TAttribute<bool> SoloPlatform = false)
{
    const bool bPlatform = Member == &FMissionRosterEntry::PlatformCount;
    const bool bFoot = Member == &FMissionRosterEntry::Swords;
    const bool bMounted = Member == &FMissionRosterEntry::Mounted;
    const auto IsSolo = [&Entry, SoloPlatform] { return Entry.IsSoloFigure() || SoloPlatform.Get(); };
    const auto Minimum = [bPlatform, IsSolo] { return bPlatform || IsSolo() ? 1 : 0; };
    const auto IsNamedInfantry = [&Entry, bFoot] { return bFoot && !Entry.InfantryProfile.IsEmpty(); };
    const auto IsApplicable = [&Entry, bPlatform, bFoot, bMounted]
    {
        if (Entry.Platform != battle::BattlePlatform::None)
            return bPlatform;
        if (Entry.bCavalry)
            return bMounted;
        return bFoot || (!bPlatform && !bMounted && Entry.InfantryProfile.IsEmpty());
    };
    const auto Limit = [&Entry, Member, Maximum, bPlatform, IsNamedInfantry, IsSolo]
    {
        if (IsSolo())
            return 1;
        if (bPlatform)
            return Maximum;
        if (IsNamedInfantry())
            return FMath::Min(MissionMaxSpecialists, MissionMaxRegiment - Entry.CommandStaffCount());
        return FMath::Min(Maximum, MissionMaxRegiment - Entry.Total() + Entry.*Member);
    };
    const auto Value = [&Entry, Member, IsNamedInfantry, IsApplicable, Minimum, IsSolo]
    {
        if (!IsApplicable())
            return Minimum();
        if (IsSolo())
            return 1;
        return IsNamedInfantry() ? Entry.Total() - Entry.CommandStaffCount() : Entry.*Member;
    };
    return SNew(SBox)
        .WidthOverride(CountWidth)
        .HeightOverride(36.f)
        .Visibility_Lambda([IsApplicable] { return IsApplicable() ? EVisibility::Visible : EVisibility::Hidden; })
        [
            SNew(SSpinBox<int32>)
            .Style(&NumberStyle())
            .IsEnabled_Lambda([&Entry, IsApplicable, IsSolo] { return Entry.bEnabled && IsApplicable() && !IsSolo(); })
            .MinValue_Lambda([Minimum]() -> TOptional<int32> { return Minimum(); })
            .MaxValue_Lambda([Limit]() -> TOptional<int32> { return Limit(); })
            .Delta(1)
            .EnableWheel(false)
            .BroadcastValueChangesPerKey(true)
            .Font(FCoreStyle::GetDefaultFontStyle("Bold", 16))
            .Justification(ETextJustify::Center)
            .ContentPadding(FMargin(6.f))
            .ToolTipText_Lambda([IsNamedInfantry, IsSolo, Tooltip]
            {
                if (IsSolo())
                    return LOCTEXT("SoloFigureCount", "Одна фигура без командного состава.");
                return IsNamedInfantry() ? LOCTEXT("NamedInfantryCountHelp", "Число солдат выбранного типа без командного состава.")
                    : Tooltip.Get();
            })
            .Value_Lambda(Value)
            .OnValueChanged_Lambda([&Entry, Member, Limit, IsApplicable, IsNamedInfantry, Value, OnEdit, Minimum, IsSolo](int32 NewValue)
            {
                if (!Entry.bEnabled || !IsApplicable() || IsSolo() || NewValue == Value())
                    return;
                const int32 Count = FMath::Clamp(NewValue, Minimum(), Limit());
                if (IsNamedInfantry())
                {
                    Entry.Swords = FMath::Min(Count, MissionMaxSwords);
                    Entry.Archers = 0;
                    Entry.Spearmen = Count - Entry.Swords;
                }
                else
                    Entry.*Member = Count;
                OnEdit.ExecuteIfBound();
            })
        ];
}

template <typename NumberType>
TSharedRef<SWidget> MakeField(float Width, TAttribute<TOptional<NumberType>> Min, TAttribute<TOptional<NumberType>> Max,
    TAttribute<FText> Tooltip,
    TAttribute<NumberType> Value, typename SSpinBox<NumberType>::FOnValueChanged OnChange,
    typename SSpinBox<NumberType>::FOnValueCommitted OnCommit = {})
{
    return SNew(SBox).WidthOverride(Width).HeightOverride(PresetControlHeight)
        [
            SNew(SSpinBox<NumberType>)
            .Style(&NumberStyle())
            .MinValue(Min)
            .MaxValue(Max)
            .Delta(NumberType(1))
            .EnableWheel(false)
            .MinFractionalDigits(0)
            .MaxFractionalDigits(2)
            .Font(FCoreStyle::GetDefaultFontStyle("Bold", 16))
            .Justification(ETextJustify::Center)
            .ContentPadding(FMargin(6.f))
            .ToolTipText(Tooltip)
            .Value(Value)
            .OnValueChanged(OnChange)
            .OnValueCommitted(OnCommit)
        ];
}

TSharedRef<SWidget> MakeColumnHeading(TAttribute<FText> Label, float Width, EHorizontalAlignment Alignment,
    bool bWrap = false)
{
    return SNew(SBox)
        .WidthOverride(Width)
        .HAlign(Alignment)
        .VAlign(VAlign_Center)
        [
            SNew(STextBlock)
            .Text(Label)
            .ColorAndOpacity(Muted)
            .Font(FCoreStyle::GetDefaultFontStyle("Bold", bWrap ? 12 : 14))
            .WrapTextAt(bWrap ? Width : 0.f)
            .Justification(bWrap ? ETextJustify::Center : ETextJustify::Left)
        ];
}

TSharedRef<SWidget> MakeGroupInput(int32 Index, FMissionRosterEntry& Entry, float Width, FSimpleDelegate OnEdit)
{
    return MakeField<int32>(Width, 1, MissionGroupsPerTeam,
        LOCTEXT("GroupHelp", "Полки одной стороны в одной группе подчиняются общему командиру"),
        TAttribute<int32>::CreateLambda([&Entry, Index] { return MissionGroup(Index, Entry); }),
        SSpinBox<int32>::FOnValueChanged::CreateLambda([&Entry, OnEdit](int32 Group)
        {
            Entry.Group = FMath::Clamp(Group, 1, MissionGroupsPerTeam);
            OnEdit.ExecuteIfBound();
        }));
}
}

namespace MainMenuSlate
{
using namespace MissionHudSlate;

const FLinearColor Gold(FColor::FromHex(TEXT("E7BF82")));
const FLinearColor DarkInk(FColor::FromHex(TEXT("211810")));
const FLinearColor Paper(FColor::FromHex(TEXT("F6F0E3")));
const FLinearColor Silver(FColor::FromHex(TEXT("B9C9D3")));
const FLinearColor Steel(FColor::FromHex(TEXT("253544")));
const FLinearColor ActiveSteel(FColor::FromHex(TEXT("4C4230")));
const FLinearColor Teal(FColor::FromHex(TEXT("31463F")));
const FLinearColor Violet(FColor::FromHex(TEXT("393749")));
const FSlateRoundedBoxBrush Shell(FLinearColor(FColor::FromHex(TEXT("111B25FA"))), 4.f,
    FLinearColor(FColor::FromHex(TEXT("806A49"))), 1.f);
const FSlateRoundedBoxBrush Section(FLinearColor(FColor::FromHex(TEXT("182632"))), 3.f, Edge, 1.f);
const FSlateRoundedBoxBrush ArtFrame(FLinearColor(FColor::FromHex(TEXT("141D25"))), 2.f,
    FLinearColor(FColor::FromHex(TEXT("806A49"))), 1.f);
const FSlateColorBrush ArtCaption(FLinearColor(FColor::FromHex(TEXT("0D1622F2"))));
const FSlateRoundedBoxBrush LockedStage(FLinearColor(FColor::FromHex(TEXT("192632"))), 4.f);
const FSlateColorBrush Divider(FLinearColor(FColor::FromHex(TEXT("536D7C"))));
const FSlateColorBrush GoldRule(Gold);

FSlateFontInfo TitleFont(float Size)
{
    static const FString FontPath = FPaths::ConvertRelativePathToFull(
        FPaths::ProjectContentDir() / TEXT("Battle/UI/OldStandard-Bold.ttf"));
    static const TSharedPtr<const FCompositeFont> Font = FPaths::FileExists(FontPath)
        ? MakeShared<FCompositeFont>(FName(TEXT("Bold")), FontPath, EFontHinting::Default, EFontLoadingPolicy::LazyLoad)
        : TSharedPtr<const FCompositeFont>();
    return Font ? FSlateFontInfo(Font, Size, FName(TEXT("Bold"))) : FCoreStyle::GetDefaultFontStyle("Bold", Size);
}

TSharedRef<STextBlock> Heading(TAttribute<FText> Text, float Size, FSlateColor Color = FSlateColor(Paper))
{
    return SNew(STextBlock).Text(Text).Font(TitleFont(Size)).ColorAndOpacity(Color).AutoWrapText(true);
}

TSharedRef<STextBlock> Body(TAttribute<FText> Text, int32 Size = 18, FSlateColor Color = FSlateColor(Silver))
{
    return SNew(STextBlock).Text(Text).ColorAndOpacity(Color).AutoWrapText(true)
        .Font(FCoreStyle::GetDefaultFontStyle("Regular", Size));
}

TSharedRef<SWidget> FramedArt(const TCHAR* Filename, EWaterlooFrame Frame = EWaterlooFrame::FullImage)
{
    return SNew(SBorder).BorderImage(&ArtFrame).Padding(3.f)
    [MakeBackground(Filename, EVisibility::HitTestInvisible, Frame)];
}

TSharedRef<SWidget> Rule(const FSlateBrush& Brush = Divider)
{
    return SNew(SBox).HeightOverride(1.f)
    [SNew(SImage).Image(&Brush).Visibility(EVisibility::HitTestInvisible)];
}

const FButtonStyle& RowStyle()
{
    static const FButtonStyle Style = FButtonStyle(ControlStyle())
        .SetNormal(FSlateRoundedBoxBrush(FLinearColor::White, 4.f))
        .SetHovered(FSlateRoundedBoxBrush(FLinearColor::White, 4.f, Gold, 1.f))
        .SetPressed(FSlateRoundedBoxBrush(FLinearColor(FColor::FromHex(TEXT("DEE4E7"))), 4.f, Gold, 1.f))
        .SetDisabled(FSlateRoundedBoxBrush(FLinearColor(FColor::FromHex(TEXT("BECBDC"))), 4.f));
    return Style;
}

const FButtonStyle& PrimaryStyle()
{
    static const FButtonStyle Style = FButtonStyle(ControlStyle())
        .SetNormal(FSlateRoundedBoxBrush(Gold, 4.f))
        .SetHovered(FSlateRoundedBoxBrush(FLinearColor(FColor::FromHex(TEXT("FFE0AF"))), 4.f))
        .SetPressed(FSlateRoundedBoxBrush(FLinearColor(FColor::FromHex(TEXT("D5A769"))), 4.f));
    return Style;
}

TSharedRef<SButton> Action(TAttribute<FText> Text, FOnClicked OnClick, bool bPrimary = false)
{
    return SNew(SButton)
        .ButtonStyle(bPrimary ? &PrimaryStyle() : &RowStyle())
        .ButtonColorAndOpacity(bPrimary ? FLinearColor::White : Steel)
        .IsFocusable(true).ContentPadding(FMargin(16, 9))
        .HAlign(HAlign_Center).VAlign(VAlign_Center)
        .OnClicked(OnClick)
        [MakeText(Text, 16, FSlateColor(bPrimary ? DarkInk : Paper), true)];
}

TSharedRef<SButton> Entry(FText Title, FText Description, const FLinearColor& Background,
    FOnClicked OnClick)
{
    return SNew(SButton)
        .ButtonStyle(&RowStyle())
        .ButtonColorAndOpacity(Background)
        .IsFocusable(true).HAlign(HAlign_Fill).VAlign(VAlign_Center).ContentPadding(FMargin(17.f, 10.f))
        .OnClicked(OnClick)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 3)
            [Heading(Title, 25.f)]
            + SVerticalBox::Slot().AutoHeight()
            [Body(Description, 15)]
        ];
}

TSharedRef<SWidget> Page(const FText& Title, const FText& Subtitle,
    const TSharedRef<SWidget>& Content, FOnClicked Back, const FSlateColor& Accent)
{
    return SNew(SBox).WidthOverride(1200.f).HeightOverride(692.f)
    [
        SNew(SBorder).BorderImage(&Shell).Padding(FMargin(28.f, 22.f))
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                [Heading(Title, 46.f, Accent)]
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                [Action(RegimentUiText::ForLanguage(
                    LOCTEXT("BackHome", "Главное меню"),
                    LOCTEXT("BackHomeEnglish", "Main Menu")), Back)]
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16)
            [Body(Subtitle)]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 19)
            [Rule(GoldRule)]
            + SVerticalBox::Slot().FillHeight(1.f)
            [Content]
        ]
    ];
}

void Focus(const TSharedPtr<SButton>& Button)
{
    if (Button && FSlateApplication::IsInitialized())
        FSlateApplication::Get().SetKeyboardFocus(Button, EFocusCause::SetDirectly);
}
}

void SRegimentMissionHud::Construct(const FArguments& InArgs)
{
    World = InArgs._World;
    SetVisibility(EVisibility::SelfHitTestInvisible);
    const auto MarchVisibility = [this]
    {
        return Stage == EMissionHudStage::Setup || Stage == EMissionHudStage::Modules ||
            Stage == EMissionHudStage::Campaigns || Stage == EMissionHudStage::Tutorials
            ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible;
    };

    ChildSlot
    [
        SNew(SOverlay)
        .Visibility(EVisibility::SelfHitTestInvisible)
        + SOverlay::Slot()
        [
            MissionHudSlate::MakeBackground(TEXT("Battlefront.png"), TAttribute<EVisibility>::CreateLambda([this]
            {
                return Stage == EMissionHudStage::Modules && !bBrowsingEras ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
            }))
        ]
        + SOverlay::Slot()
        [
            MissionHudSlate::MakeBackground(TEXT("CampaignTable.png"), TAttribute<EVisibility>::CreateLambda([this]
            {
                return Stage == EMissionHudStage::Setup || Stage == EMissionHudStage::Campaigns || Stage == EMissionHudStage::Tutorials ||
                    (Stage == EMissionHudStage::Modules && bBrowsingEras)
                    ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
            }))
        ]
        + SOverlay::Slot()
        [
            SNew(SBorder)
            .Visibility_Lambda([this]
            {
                return Stage == EMissionHudStage::Modules && !bBrowsingEras ? EVisibility::Visible : EVisibility::Collapsed;
            })
            .BorderImage(&MissionHudSlate::ModuleBackdrop)
            .Padding(FMargin(26.f, 22.f))
            [
                SNew(SScaleBox)
                .HAlign(HAlign_Center)
                .VAlign(VAlign_Center)
                .Stretch(EStretch::ScaleToFit)
                .StretchDirection(EStretchDirection::DownOnly)
                [
                    MakeModulePanel()
                ]
            ]
        ]
        + SOverlay::Slot()
        [
            SNew(SBorder)
            .Visibility_Lambda([this]
            {
                return Stage == EMissionHudStage::Modules && bBrowsingEras
                    ? EVisibility::Visible : EVisibility::Collapsed;
            })
            .BorderImage(&MissionHudSlate::SetupBackdrop)
            .Padding(FMargin(22.f))
            [
                SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
                [MakeBattleLibrary()]
            ]
        ]
        + SOverlay::Slot()
        [
            SNew(SBorder)
            .Visibility_Lambda([this]
            {
                return Stage == EMissionHudStage::Setup ? EVisibility::Visible : EVisibility::Collapsed;
            })
            .BorderImage(&MissionHudSlate::SetupBackdrop)
            .Padding(FMargin(22.f))
            [
                SNew(SScaleBox)
                .Stretch(EStretch::ScaleToFit)
                .StretchDirection(EStretchDirection::DownOnly)
                [
                    MakeSetupPanel()
                ]
            ]
        ]
        + SOverlay::Slot()
        [
            SNew(SBorder)
            .Visibility_Lambda([this]
            {
                return Stage == EMissionHudStage::Campaigns ? EVisibility::Visible : EVisibility::Collapsed;
            })
            .BorderImage(&MissionHudSlate::SetupBackdrop)
            .Padding(FMargin(22.f))
            [
                SNew(SScaleBox)
                .Stretch(EStretch::ScaleToFit)
                .StretchDirection(EStretchDirection::DownOnly)
                [MakeCampaignPanel()]
            ]
        ]
        + SOverlay::Slot()
        [
            SNew(SBorder)
            .Visibility_Lambda([this]
            {
                return Stage == EMissionHudStage::Tutorials ? EVisibility::Visible : EVisibility::Collapsed;
            })
            .BorderImage(&MissionHudSlate::SetupBackdrop)
            .Padding(FMargin(22.f))
            [
                SNew(SScaleBox)
                .Stretch(EStretch::ScaleToFit)
                .StretchDirection(EStretchDirection::DownOnly)
                [MakeTutorialPanel()]
            ]
        ]
        + SOverlay::Slot().VAlign(VAlign_Top).Padding(12, 18, 12, 0)
        [
            SNew(SScaleBox)
            .Visibility_Lambda(MarchVisibility)
            .Stretch(EStretch::ScaleToFit)
            .StretchDirection(EStretchDirection::DownOnly)
            [
                MakeMarchStatus()
            ]
        ]
        + SOverlay::Slot().VAlign(VAlign_Bottom).Padding(12, 0, 12, 18)
        [
            SNew(SScaleBox)
            .Visibility_Lambda(MarchVisibility)
            .Stretch(EStretch::ScaleToFit)
            .StretchDirection(EStretchDirection::DownOnly)
            [
                MakeMarchHelp()
            ]
        ]
    ];
    RefreshScenarioBriefing();
}

void SRegimentMissionHud::ShowModuleMenu()
{
    bBrowsingEras = false;
    SetStatus(EMissionHudStage::Modules, 0);
    MainMenuSlate::Focus(FirstModuleButton);
}

void SRegimentMissionHud::ShowBattleLibrary()
{
    bBrowsingEras = true;
    SetStatus(EMissionHudStage::Modules, 0);
    MainMenuSlate::Focus(FirstEraButton);
}

FReply SRegimentMissionHud::BackToMainMenu()
{
    RegimentAudioSettings::PlayMenuSound(World, RegimentAudioSettings::EMenuSound::Back);
    ShowModuleMenu();
    return FReply::Handled();
}

FReply SRegimentMissionHud::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent)
{
    if (KeyEvent.GetKey() != EKeys::Escape || KeyEvent.IsRepeat())
        return SCompoundWidget::OnKeyDown(Geometry, KeyEvent);
    if (Stage == EMissionHudStage::Campaigns && CampaignPreview)
    {
        RegimentAudioSettings::PlayMenuSound(World, RegimentAudioSettings::EMenuSound::Back);
        ShowCampaignMenu();
        return FReply::Handled();
    }
    if (Stage == EMissionHudStage::Campaigns || Stage == EMissionHudStage::Tutorials ||
        (Stage == EMissionHudStage::Modules && bBrowsingEras))
        return BackToMainMenu();
    if (Stage == EMissionHudStage::Setup)
    {
        if (SetupStep == ESetupStep::Scenario)
            return ReturnToModules();
        SetSetupStep(static_cast<ESetupStep>(static_cast<int32>(SetupStep) - 1));
        return FReply::Handled().SetUserFocus(SetupStepButtons[static_cast<int32>(SetupStep)], EFocusCause::SetDirectly);
    }
    return SCompoundWidget::OnKeyDown(Geometry, KeyEvent);
}

void SRegimentMissionHud::ShowCampaignMenu()
{
    CampaignNotice = FText::GetEmpty();
    CampaignBriefingMap.Reset();
    CampaignPreview.Reset();
    CampaignScreen->SetActiveWidgetIndex(0);
    SetStatus(EMissionHudStage::Campaigns, 0);
    MainMenuSlate::Focus(FirstCampaignButton);
}

void SRegimentMissionHud::ShowTutorialMenu()
{
    TutorialNotice = FText::GetEmpty();
    SetStatus(EMissionHudStage::Tutorials, 0);
    MainMenuSlate::Focus(FirstLessonButton);
}

void SRegimentMissionHud::SetModuleContext(const FString& Id, const FMissionPreset& Preset)
{
    ModuleId = Id;
    SetupStep = ESetupStep::Scenario;
    ArmyRosterTeam = 0;
    SetPreset(Preset);
    ScenarioFilter = EScenarioFilter::All;
    ScenarioQuery.Reset();
    if (ScenarioSearch)
        ScenarioSearch->SetText(FText::GetEmpty());
    RefreshPresetOptions();
    if (PresetName)
        PresetName->SetText(PendingCopyNames.FindRef(ModuleId));
    if (BriefingCopyName)
        BriefingCopyName->SetText(FText::GetEmpty());
    ClearPresetNotice();
    SetStatus(EMissionHudStage::Setup, 0);
}

FReply SRegimentMissionHud::SelectModule(FString Id)
{
    if (OnSelectModule)
    {
        OnSelectModule(Id);
        RegimentAudioSettings::PlayMenuSound(World, Stage == EMissionHudStage::Setup
            ? RegimentAudioSettings::EMenuSound::Confirm : RegimentAudioSettings::EMenuSound::Error);
    }
    if (Stage == EMissionHudStage::Setup && FirstScenarioButton)
        return FReply::Handled().SetUserFocus(FirstScenarioButton.ToSharedRef(), EFocusCause::SetDirectly);
    return FReply::Handled();
}

FReply SRegimentMissionHud::OpenStaffEditor()
{
    SelectModule(FString());
    if (Stage != EMissionHudStage::Setup || !ModuleId.IsEmpty())
        return FReply::Handled();

    if (Draft.IsReadOnly())
    {
        FMissionPreset Starter;
        if (!RegimentGameModules::OpenPlayable(FStringView{}, Starter) || Starter.IsReadOnly())
            return FReply::Handled();
        StaffEraDrafts.Reset();
        SetPreset(Starter);
        if (OnTerrainChanged)
            OnTerrainChanged(Draft);
    }

    SetSetupStep(ESetupStep::Deployment);
    return FReply::Handled().SetUserFocus(SetupStepButtons[static_cast<int32>(SetupStep)], EFocusCause::SetDirectly);
}

void SRegimentMissionHud::RememberDraftAndShowModules()
{
    if (Stage == EMissionHudStage::Setup && PresetName)
        PendingCopyNames.Add(ModuleId, PresetName->GetText());
    if (OnReturnToModules)
        OnReturnToModules(Draft);
}

FReply SRegimentMissionHud::SwitchScenarioEra(FString Id)
{
    if (Stage != EMissionHudStage::Setup || Id == ModuleId || !OnReturnToModules || !OnSelectModule)
        return FReply::Handled();
    RememberDraftAndShowModules();
    return SelectModule(MoveTemp(Id));
}

FReply SRegimentMissionHud::ReturnToModules()
{
    RegimentAudioSettings::PlayMenuSound(World, RegimentAudioSettings::EMenuSound::Back);
    const bool bReturnToEras = !ModuleId.IsEmpty() && ModuleId != MagicalMedievalEraId;
    RememberDraftAndShowModules();
    if (Stage == EMissionHudStage::Modules && bReturnToEras)
        ShowBattleLibrary();
    return FReply::Handled();
}

void SRegimentMissionHud::SetTerrain(battle::MarchTerrain InTerrain)
{
    if (Draft.Terrain != InTerrain)
    {
        Draft.Terrain = InTerrain;
        ResetDeploymentPreview();
        Invalidate(EInvalidateWidgetReason::Layout);
    }
}

void SRegimentMissionHud::SetPreset(const FMissionPreset& Preset)
{
    const FString PreviousName = Draft.Name;
    Draft = Preset;
    if (Draft.Name.IsEmpty())
        Draft.Name = PreviousName;
    ResetScenarioPreview();
    ResetDeploymentPreview();
    Invalidate(EInvalidateWidgetReason::Layout);
}

void SRegimentMissionHud::ChooseTerrain(battle::MarchTerrain InTerrain)
{
    if (Draft.IsReadOnly())
        return;
    SetTerrain(InTerrain);
    if (InTerrain == battle::MarchTerrain::StirlingBridge)
        Draft.Objective.Crossing = 1;
    ClearPresetNotice();
    if (!Draft.PaintedTerrain.IsEmpty())
        PresetStatus = LOCTEXT("PaintedTerrainPreserved", "Добавленные области перенесены на новую карту с прежними координатами.");
    if (OnTerrainChanged)
        OnTerrainChanged(Draft);
}

void SRegimentMissionHud::ChooseFieldSize(battle::MarchField Field)
{
    if (Draft.IsReadOnly() || Draft.Field == Field)
        return;

    const float HalfWidth = Field.HalfWidth();
    const float HalfHeight = Field.HalfHeight();
    if (Draft.PaintedTerrain.ContainsByPredicate([HalfWidth, HalfHeight](const battle::Obstacle& Area)
    {
        return Area.min_x < -HalfWidth || Area.max_x > HalfWidth ||
            Area.min_y < -HalfHeight || Area.max_y > HalfHeight;
    }))
    {
        bPresetError = true;
        PresetStatus = LOCTEXT("FieldWouldCropTerrain",
            "Изменение размера обрежет добавленную область. Выберите больший размер или сотрите область в расстановке.");
        return;
    }

    Draft.Field = Field;
    ClearPresetNotice();
    Invalidate(EInvalidateWidgetReason::Layout);
}

void SRegimentMissionHud::ChooseStaffEra(FString Id)
{
    if (!ModuleId.IsEmpty() || Draft.IsReadOnly() || ScenarioPreview || Id == Draft.Era.Id)
        return;
    const auto* Era = RegimentEraCatalog::Find(Id);
    if (!Era && !Id.IsEmpty())
        return;

    StaffEraDrafts.Add(Draft.Era.Id, Draft);
    if (const auto* Previous = StaffEraDrafts.Find(Id))
    {
        Draft.Era = Previous->Era;
        Draft.bRegimentTactics = Previous->bRegimentTactics;
        Draft.bRiskyVolley = Previous->bRiskyVolley;
        Draft.bSmokeExercise = Previous->bSmokeExercise;
        Draft.Individuals = Previous->Individuals;
        for (int32 Index = 0; Index < Draft.Roster.Num(); ++Index)
        {
            auto& Row = Draft.Roster[Index];
            const auto X = Row.StartX;
            const auto Y = Row.StartY;
            Row = Previous->Roster[Index];
            Row.StartX = X;
            Row.StartY = Y;
        }
    }
    else
    {
        if (Era)
            RegimentMissionPresets::ApplyEra(Draft, *Era);
        else
        {
            Draft.Era = {};
            Draft.bRegimentTactics = true;
            Draft.bRiskyVolley = false;
        }
        Draft.bSmokeExercise = false;
        Draft.Individuals = {};
        for (int32 Index = 0; Index < Draft.Roster.Num(); ++Index)
        {
            auto& Row = Draft.Roster[Index];
            Row.FactionOverride.Reset();
            MissionHudSlate::AdaptRosterToFaction(Row, RosterFaction(Index));
        }
    }
    ClearPresetNotice();
    PresetStatus = LOCTEXT("StaffEraChanged",
        "Рельеф остался прежним. Чтобы вернуть прежний состав армий, выберите предыдущую эпоху.");
    if (SetupStep == ESetupStep::Deployment)
        RefreshDeploymentPreview();
    else if (SetupStep == ESetupStep::Scenario)
        RefreshScenarioBriefing();
    else
        Invalidate(EInvalidateWidgetReason::Layout);
}

void SRegimentMissionHud::ChooseFaction(bool bBlue, FString Id)
{
    if (Draft.IsReadOnly())
        return;
    const FRegimentEraDefinition* Era = RegimentEraCatalog::Find(Draft.Era.Id);
    const auto* Faction = Era ? RegimentEraCatalog::FindFaction(*Era, FStringView(Id)) : nullptr;
    if (!Faction)
        return;

    FString& Selected = bBlue ? Draft.Era.BlueFaction : Draft.Era.OrangeFaction;
    if (Selected != Id)
    {
        Selected = MoveTemp(Id);
        bool bChangedRoster = false;
        for (auto& Individual : Draft.Individuals[bBlue ? 0 : 1])
            if (const auto* Profile = MissionIndividualProfile(Individual.Kind);
                Profile && !MissionCanRecruit(*Faction, *Profile))
            {
                Individual = {};
                bChangedRoster = true;
            }
        for (int32 Slot = 0; Slot < MissionMaxRegimentsPerTeam; ++Slot)
        {
            const int32 Index = MissionRosterIndex(bBlue ? 0 : 1, Slot);
            auto& Row = Draft.Roster[Index];
            if (!Row.FactionOverride.IsEmpty())
                continue;
            bChangedRoster |= MissionHudSlate::AdaptRosterToFaction(Row, Faction);
        }
        ClearPresetNotice();
        if (bChangedRoster)
            PresetStatus = LOCTEXT("FactionChangedRoster",
                "Недоступные типы войск заменены базовыми. Персонажи, которых новая фракция не может нанять, убраны.");
        Invalidate(EInvalidateWidgetReason::Layout);
    }
}

void SRegimentMissionHud::ClearPresetNotice()
{
    PresetStatus = FText::GetEmpty();
    bPresetError = false;
    ResetDeploymentPreview();
}

bool SRegimentMissionHud::IsCurrentScenario(const FMissionPresetListItem& Option) const
{
    if (Draft.Id.IsValid())
        return Draft.Id == Option.Id;
    return Draft.EditableCopyId.IsValid() ? Draft.EditableCopyId == Option.Id
        : Option.bBuiltIn && Draft.Name == Option.Name;
}

const FMissionPreset& SRegimentMissionHud::PreviewedPreset() const
{
    return ScenarioPreview ? ScenarioPreview.GetValue() : Draft;
}

void SRegimentMissionHud::ResetScenarioPreview()
{
    ScenarioPreview.Reset();
    PreviewId.Invalidate();
    RefreshScenarioBriefing();
}

void SRegimentMissionHud::RefreshPresetOptions()
{
    const FString Directory = RegimentMissionPresets::Directory();
    ScenarioOptions = RegimentGameModules::PlayablePresets(FStringView(ModuleId), Directory);
    if (ModuleId.IsEmpty())
    {
        ScenarioOptions.RemoveAll([](const auto& Item) { return !Item.bBuiltIn; });
        ScenarioOptions.Append(RegimentMissionPresets::List(Directory));
    }
    ScenarioOptions.StableSort([](const auto& Left, const auto& Right)
    {
        return Left.bSharedAcrossModules < Right.bSharedAcrossModules;
    });
    RebuildScenarioList();
}

void SRegimentMissionHud::ChangeScenarioSearch(const FText& Query)
{
    ScenarioQuery = Query.ToString().TrimStartAndEnd();
    ScenarioQuery.ReplaceInline(TEXT("ё"), TEXT("е"), ESearchCase::IgnoreCase);
    RebuildScenarioList();
}

void SRegimentMissionHud::RebuildScenarioList()
{
    using namespace MissionHudSlate;
    if (!ScenarioList)
        return;

    ScenarioList->ClearChildren();
    FirstScenarioButton.Reset();
    auto Options = ScenarioOptions.FilterByPredicate([this](const FMissionPresetListItem& Option)
    {
        if ((ScenarioFilter == EScenarioFilter::Historical && !Option.bHistorical) ||
            (ScenarioFilter == EScenarioFilter::Saved && Option.bBuiltIn))
            return false;
        if (ScenarioQuery.IsEmpty())
            return true;
        FString Name = Option.Name;
        Name.ReplaceInline(TEXT("ё"), TEXT("е"), ESearchCase::IgnoreCase);
        return Name.Contains(ScenarioQuery, ESearchCase::IgnoreCase);
    });
    int32 HistoricalCount = 0;
    int32 SavedCount = 0;
    for (const auto& Option : Options)
    {
        HistoricalCount += Option.bHistorical ? 1 : 0;
        SavedCount += Option.bBuiltIn ? 0 : 1;
    }
    const FText ResultCountFormat = ModuleId == MagicalMedievalEraId
        ? LOCTEXT("ChronicleResultCount", "Всего {0}  ·  По хроникам {1}  ·  Мои {2}")
        : LOCTEXT("ScenarioResultCount", "Всего {0}  ·  Исторические {1}  ·  Мои {2}");
    ScenarioResultCount = FText::Format(ResultCountFormat,
        FText::AsNumber(Options.Num()), FText::AsNumber(HistoricalCount), FText::AsNumber(SavedCount));

    for (const bool bBuiltIn : {true, false})
    {
        bool bAddedHeading = false;
        for (const auto& Option : Options)
        {
            if (Option.bBuiltIn != bBuiltIn)
                continue;
            if (!bAddedHeading)
            {
                ScenarioList->AddSlot().AutoHeight().Padding(0, bBuiltIn ? 0.f : 14.f, 0, 9.f)
                [
                    MakeText(bBuiltIn ? LOCTEXT("BuiltInScenarios", "Готовые сценарии")
                                      : LOCTEXT("SavedScenarios", "Мои сценарии"), 15, FSlateColor(Muted), true)
                ];
                bAddedHeading = true;
            }

            const FText Label = FText::FromString(Option.Name);
            const FText Kind = Option.bHistorical
                ? (Option.EraId == MagicalMedievalEraId ? LOCTEXT("ChronicleKind", "По хроникам") :
                    LOCTEXT("HistoricalKind", "Историческая")) :
                Option.bPlayableExercise ? LOCTEXT("ExerciseKind", "Учебная") : FText::GetEmpty();
            auto Button = SNew(SButton)
                .ButtonStyle(&AtlasRowStyle())
                .ButtonColorAndOpacity_Lambda([this, Option]
                {
                    return FSlateColor((ScenarioPreview ? PreviewId == Option.Id : IsCurrentScenario(Option))
                        ? AtlasSelected : AtlasSurface);
                })
                .ContentPadding(FMargin(12.f, 9.f))
                .HAlign(HAlign_Fill)
                .ToolTipText(Label)
                .OnClicked(FOnClicked::CreateSP(this, &SRegimentMissionHud::PreviewScenario, Option))
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                    [
                        SNew(STextBlock).Text(Label).ColorAndOpacity(Ink).AutoWrapText(true)
                        .Font(FCoreStyle::GetDefaultFontStyle("Bold", 16))
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(7, 0, 0, 0)
                    [
                        SNew(STextBlock).Text(Kind).ColorAndOpacity(AtlasAccent)
                        .Visibility(Kind.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible)
                        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
                    ]
                ];
            ScenarioList->AddSlot().AutoHeight().Padding(0, 0, 0, 6)[Button];
            if (!FirstScenarioButton || (ScenarioPreview ? PreviewId == Option.Id : IsCurrentScenario(Option)))
                FirstScenarioButton = Button;
        }
    }
    if (Options.IsEmpty())
    {
        ScenarioList->AddSlot().AutoHeight()
        [
            SNew(STextBlock)
            .Text(LOCTEXT("NoScenarios", "Битвы не найдены. Измените поиск или фильтр."))
            .AutoWrapText(true)
            .Font(FCoreStyle::GetDefaultFontStyle("Regular", 16))
            .ColorAndOpacity(Muted)
        ];
    }
}

FReply SRegimentMissionHud::PreviewScenario(FMissionPresetListItem Option)
{
    using RegimentAudioSettings::EMenuSound;
    using RegimentAudioSettings::PlayMenuSound;
    ClearPresetNotice();
    if (IsCurrentScenario(Option))
    {
        ResetScenarioPreview();
        PlayMenuSound(World, EMenuSound::Click);
        return FReply::Handled();
    }

    FMissionPreset Preview;
    const FString Directory = RegimentMissionPresets::Directory();
    const bool bLoaded = ModuleId.IsEmpty() && !Option.bBuiltIn
        ? RegimentMissionPresets::Load(Directory, Option.Id, Preview, PresetStatus)
        : RegimentGameModules::LoadPlayable(FStringView(ModuleId), Directory, Option, Preview, PresetStatus);
    if (!bLoaded)
    {
        if (PresetStatus.IsEmpty())
            PresetStatus = LOCTEXT("BuiltInNotFound", "Не удалось открыть сценарий. Выберите другой.");
        bPresetError = true;
        PlayMenuSound(World, EMenuSound::Error);
        return FReply::Handled();
    }

    ScenarioPreview = MoveTemp(Preview);
    PreviewId = Option.Id;
    RefreshScenarioBriefing();
    PlayMenuSound(World, EMenuSound::Click);
    return FReply::Handled();
}

FReply SRegimentMissionHud::SaveActivePreset()
{
    if (Draft.IsReadOnly() || !Draft.EditableCopyId.IsValid())
        return FReply::Handled();
    bPresetError = !RegimentMissionPresets::Save(RegimentMissionPresets::Directory(), Draft.EditableCopyId, Draft, PresetStatus);
    if (!bPresetError)
    {
        RefreshPresetOptions();
        PresetStatus = LOCTEXT("SavedEdits", "Изменения сохранены.");
    }
    RegimentAudioSettings::PlayMenuSound(World, bPresetError
        ? RegimentAudioSettings::EMenuSound::Error : RegimentAudioSettings::EMenuSound::Confirm);
    return FReply::Handled();
}

FReply SRegimentMissionHud::SavePresetCopy(bool bFromBriefing)
{
    TSharedPtr<SEditableTextBox> NameInput = bFromBriefing ? BriefingCopyName : PresetName;
    if (!NameInput || (bFromBriefing ? !PreviewedPreset().IsReadOnly() : Draft.IsReadOnly()))
        return FReply::Handled();

    FMissionPreset Copy = bFromBriefing ? PreviewedPreset() : Draft;
    FString Name = NameInput->GetText().ToString().TrimStartAndEnd();
    if (bFromBriefing && Name.IsEmpty())
        Name = FText::Format(LOCTEXT("DefaultCopyTitle", "Копия · {0}"), FText::FromString(Copy.Name)).ToString();
    Copy.Name = MoveTemp(Name);
    FGuid SavedId;
    bPresetError = !RegimentMissionPresets::SaveCopy(RegimentMissionPresets::Directory(), Copy, SavedId, PresetStatus);
    if (!bPresetError)
    {
        Copy.Id.Invalidate();
        Copy.EditableCopyId = SavedId;
        Copy.HistoricalIdentity.Invalidate();
        Copy.bReadOnlyPreset = false;
        if (bFromBriefing)
        {
            if (ModuleId.IsEmpty())
                StaffEraDrafts.Reset();
            SetPreset(Copy);
        }
        else
        {
            // The saved identity changes while the map and its undo history remain available for editing.
            const bool bMapIdentityChanged = Draft.Id != Copy.Id;
            Draft.Name = Copy.Name;
            Draft.Id = Copy.Id;
            Draft.EditableCopyId = Copy.EditableCopyId;
            if (bMapIdentityChanged)
            {
                ResetDeploymentPreview();
                if (SetupStep == ESetupStep::Deployment)
                    RefreshDeploymentPreview();
            }
        }
        RefreshPresetOptions();
        NameInput->SetText(FText::GetEmpty());
        if (bFromBriefing)
        {
            SetSetupStep(ESetupStep::Battlefield);
            if (OnTerrainChanged)
                OnTerrainChanged(Draft);
        }
        PresetStatus = LOCTEXT("PresetSaved", "Копия сохранена. Можно изменить карту, армии и расстановку.");
    }
    RegimentAudioSettings::PlayMenuSound(World, bPresetError
        ? RegimentAudioSettings::EMenuSound::Error : RegimentAudioSettings::EMenuSound::Confirm);
    return FReply::Handled();
}

FReply SRegimentMissionHud::StartMission()
{
    bPresetError = !RegimentMissionPresets::Validate(Draft, PresetStatus);
    RegimentAudioSettings::PlayMenuSound(World, bPresetError
        ? RegimentAudioSettings::EMenuSound::Error : RegimentAudioSettings::EMenuSound::Confirm);
    if (!bPresetError && OnStart)
        OnStart(Draft);
    return FReply::Handled();
}

TSharedRef<SWidget> SRegimentMissionHud::MakePresetControls()
{
    using namespace MissionHudSlate;
    return SNew(SHorizontalBox)
        .Visibility_Lambda([this]
        {
            return !Draft.IsReadOnly() &&
                (SetupStep == ESetupStep::Armies || SetupStep == ESetupStep::Deployment || SetupStep == ESetupStep::Launch)
                ? EVisibility::Visible : EVisibility::Collapsed;
        })
        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
        [
            SNew(SBox).Visibility_Lambda([this]
            {
                return Draft.EditableCopyId.IsValid() ? EVisibility::Visible : EVisibility::Collapsed;
            })
            [
                MakeControl(LOCTEXT("SavePreset", "Сохранить"),
                    LOCTEXT("SavePresetHelp", "Записать изменения в открытую копию сценария"),
                    128.f, PresetControlHeight, FSlateColor(ControlTint),
                    FOnClicked::CreateSP(this, &SRegimentMissionHud::SaveActivePreset), true)
            ]
        ]
        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
        [
            SNew(SBox).WidthOverride(255.f).HeightOverride(PresetControlHeight)
            [
                SAssignNew(PresetName, SEditableTextBox)
                .Style(&PresetNameStyle())
                .Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
                .Padding(FMargin(10, 3))
                .HintText(LOCTEXT("CopyName", "Название сценария"))
            ]
        ]
        + SHorizontalBox::Slot().AutoWidth()
        [
            MakeControl(LOCTEXT("SavePresetCopy", "Сохранить копию"),
                LOCTEXT("SavePresetCopyHelp", "Сохранить открытый сценарий под новым именем"),
                200.f, PresetControlHeight, FSlateColor(ControlTint),
                FOnClicked::CreateSP(this, &SRegimentMissionHud::SavePresetCopy, false), true)
        ];
}

TSharedRef<SWidget> SRegimentMissionHud::MakeTerrainSelector()
{
    using battle::MarchTerrain;
    const auto Top = SNew(SHorizontalBox);
    const auto Bottom = SNew(SHorizontalBox);
    const auto Historic = SNew(SHorizontalBox);
    const auto EuropeanBattlefields = SNew(SHorizontalBox);
    const auto OtherBattlefields = SNew(SHorizontalBox);
    const auto EraBattlefields = SNew(SVerticalBox);
    const auto AddOption = [this](const TSharedRef<SHorizontalBox>& Row, MarchTerrain Option)
    {
        const FText Label = MissionHudSlate::TerrainName(Option);
        Row->AddSlot().AutoWidth().Padding(0, 0, 8, 0)
        [
            MissionHudSlate::MakeControl(Label, Label, Option == MarchTerrain::StirlingBridge ? 218.f : 188.f, 38.f,
                TAttribute<FSlateColor>::CreateLambda([this, Option] {
                    return FSlateColor(Draft.Terrain == Option ? MissionHudSlate::SelectedTint : MissionHudSlate::ControlTint);
                }),
                FOnClicked::CreateLambda([this, Option]
                {
                    ChooseTerrain(Option);
                    return FReply::Handled();
                }), true)
        ];
    };
    const auto AddEraRow = [this, &AddOption, &EraBattlefields](const TCHAR* Era,
        std::initializer_list<MarchTerrain> Terrains)
    {
        const auto Row = SNew(SHorizontalBox).Visibility_Lambda([this, EraId = FString(Era)]
        {
            return Draft.Era.Id == EraId ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
        });
        for (const auto Terrain : Terrains)
            AddOption(Row, Terrain);
        EraBattlefields->AddSlot().AutoHeight().Padding(0, 0, 0, 7)[Row];
    };
    AddOption(Top, MarchTerrain::River);
    AddOption(Top, MarchTerrain::OpenField);
    AddOption(Top, MarchTerrain::Hill);
    AddOption(Bottom, MarchTerrain::StoneWalls);
    AddOption(Bottom, MarchTerrain::StirlingBridge);
    AddOption(Historic, MarchTerrain::Cannae);
    AddOption(Historic, MarchTerrain::Peipus);
    AddOption(EuropeanBattlefields, MarchTerrain::Agincourt);
    AddOption(EuropeanBattlefields, MarchTerrain::Waterloo);
    AddOption(OtherBattlefields, MarchTerrain::Poltava);
    AddOption(OtherBattlefields, MarchTerrain::Nagashino);
    AddOption(OtherBattlefields, MarchTerrain::Sekigahara);
    AddEraRow(TEXT("ancient"), {MarchTerrain::Gaugamela, MarchTerrain::Zama});
    AddEraRow(TEXT("ancient"), {MarchTerrain::Thermopylae, MarchTerrain::Granicus, MarchTerrain::Issus});
    AddEraRow(TEXT("ancient"), {MarchTerrain::Chaeronea, MarchTerrain::Hydaspes, MarchTerrain::Alesia});
    AddEraRow(TEXT("high_medieval"), {MarchTerrain::Dorylaeum, MarchTerrain::Kalka});
    AddEraRow(TEXT("high_medieval"), {MarchTerrain::Hastings, MarchTerrain::Bouvines});
    AddEraRow(TEXT("late_medieval"), {MarchTerrain::Crecy, MarchTerrain::Grunwald});
    AddEraRow(TEXT("late_medieval"), {MarchTerrain::Patay, MarchTerrain::Castillon, MarchTerrain::Bosworth});
    AddEraRow(TEXT("renaissance"), {MarchTerrain::Breitenfeld, MarchTerrain::Lutzen});
    AddEraRow(TEXT("renaissance"), {MarchTerrain::Nordlingen, MarchTerrain::Rocroi});
    AddEraRow(TEXT("sengoku"), {MarchTerrain::Kawanakajima, MarchTerrain::Mikatagahara, MarchTerrain::Okehazama});
    AddEraRow(TEXT("great_northern_war"), {MarchTerrain::Narva, MarchTerrain::Lesnaya});
    AddEraRow(TEXT("great_northern_war"), {MarchTerrain::Fraustadt, MarchTerrain::Kliszow});
    AddEraRow(TEXT("napoleonic"), {MarchTerrain::Austerlitz, MarchTerrain::Borodino});
    AddEraRow(TEXT("napoleonic"), {MarchTerrain::Marengo, MarchTerrain::Jena, MarchTerrain::Wachau});
    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 7)[Top]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 7)[Bottom]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 7)[Historic]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 7)[EuropeanBattlefields]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 7)[OtherBattlefields]
        + SVerticalBox::Slot().AutoHeight()[EraBattlefields];
}

TSharedRef<SWidget> SRegimentMissionHud::MakeFieldSizeControls()
{
    using namespace MissionHudSlate;
    const auto Controls = SNew(SHorizontalBox);
    const auto AddDimension = [this, &Controls](const FText& Label, bool bWidth, int32 Min, int32 Max)
    {
        const auto UpdateDimension = [this, bWidth, Min, Max](int32 Value)
        {
            auto Field = Draft.Field;
            (bWidth ? Field.width_m : Field.height_m) = FMath::Clamp(Value, Min, Max);
            ChooseFieldSize(Field);
        };
        Controls->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)
        [MakeText(Label, 15, FSlateColor(Muted), true)];
        Controls->AddSlot().AutoWidth().Padding(0, 0, 18, 0)
        [
            MakeField<int32>(90.f, Min, Max,
                FText::Format(LOCTEXT("FieldDimensionHelp", "Допустимый размер от {0} до {1} м"), Min, Max),
                TAttribute<int32>::CreateLambda([this, bWidth] { return bWidth ? Draft.Field.width_m : Draft.Field.height_m; }),
                SSpinBox<int32>::FOnValueChanged::CreateLambda(UpdateDimension),
                SSpinBox<int32>::FOnValueCommitted::CreateLambda([this, UpdateDimension](int32 Value, ETextCommit::Type)
                {
                    UpdateDimension(Value);
                    if (OnTerrainChanged)
                        OnTerrainChanged(Draft);
                }))
        ];
    };
    AddDimension(LOCTEXT("FieldWidth", "Ширина, м"), true, MissionMinFieldWidth, MissionMaxFieldWidth);
    AddDimension(LOCTEXT("FieldHeight", "Глубина, м"), false, MissionMinFieldHeight, MissionMaxFieldHeight);
    return Controls;
}

void SRegimentMissionHud::SetSetupStep(ESetupStep Step)
{
    if (Step == ESetupStep::Scenario || (!ScenarioPreview && !Draft.IsReadOnly()))
    {
        const bool bStepChanged = SetupStep != Step;
        SetupStep = Step;
        if (SetupStep == ESetupStep::Scenario)
            RefreshScenarioBriefing();
        else if (SetupStep == ESetupStep::Deployment && (bStepChanged || !DeploymentPreview))
            RefreshDeploymentPreview();
        else
            Invalidate(EInvalidateWidgetReason::Layout);
    }
}

FText SRegimentMissionHud::NextStepLabel() const
{
    switch (SetupStep)
    {
        case ESetupStep::Scenario:
            if (PreviewedPreset().IsReadOnly())
                return LOCTEXT("StartHistoricalBattle", "Начать битву");
            return ScenarioPreview ? LOCTEXT("ApplyScenario", "Выбрать и продолжить")
                                   : LOCTEXT("ContinueToMap", "К карте и цели");
        case ESetupStep::Battlefield: return LOCTEXT("ContinueToArmies", "К армиям");
        case ESetupStep::Armies: return LOCTEXT("ContinueToDeployment", "К расстановке");
        case ESetupStep::Deployment: return LOCTEXT("ContinueToLaunch", "К запуску");
        case ESetupStep::Launch:
            return Draft.StartsInBattle() ? LOCTEXT("StartBattle", "Начать бой") : LOCTEXT("StartMarch", "Начать поход");
    }
    return FText::GetEmpty();
}

FText SRegimentMissionHud::SetupStatus() const
{
    if (!PresetStatus.IsEmpty())
        return PresetStatus;
    if (ScenarioPreview && !ScenarioPreview->IsReadOnly())
        return LOCTEXT("ScenarioPending", "При продолжении загрузятся исходные настройки выбранного сценария.");
    return FText::GetEmpty();
}

FReply SRegimentMissionHud::AdvanceSetup()
{
    if (SetupStep == ESetupStep::Launch)
        return StartMission();

    if (SetupStep == ESetupStep::Scenario && ScenarioPreview)
    {
        auto Preset = MoveTemp(ScenarioPreview.GetValue());
        if (ModuleId.IsEmpty())
            StaffEraDrafts.Reset();
        SetPreset(Preset);
        ClearPresetNotice();
        if (OnTerrainChanged)
            OnTerrainChanged(Draft);
    }
    if (SetupStep == ESetupStep::Scenario && Draft.IsReadOnly())
        return StartMission();
    SetSetupStep(static_cast<ESetupStep>(static_cast<int32>(SetupStep) + 1));
    RegimentAudioSettings::PlayMenuSound(World, RegimentAudioSettings::EMenuSound::Confirm);
    return FReply::Handled();
}

TSharedRef<SWidget> SRegimentMissionHud::MakeSetupSteps()
{
    using namespace MainMenuSlate;
    const auto Steps = SNew(SHorizontalBox)
        .Visibility_Lambda([this]
        {
            return Draft.IsReadOnly() || PreviewedPreset().IsReadOnly() ? EVisibility::Collapsed : EVisibility::Visible;
        });
    const auto AddStep = [this, &Steps](ESetupStep Step, FText Name)
    {
        FText Label = FText::Format(LOCTEXT("StepNumberAndName", "{0}. {1}"), static_cast<int32>(Step) + 1, Name);
        const auto Button = SNew(SButton)
            .ButtonStyle(&RowStyle())
            .ContentPadding(FMargin(12, 11))
            .HAlign(HAlign_Left)
            .ButtonColorAndOpacity_Lambda([this, Step]
            {
                return FSlateColor(SetupStep == Step ? Gold : Steel);
            })
            .IsEnabled_Lambda([this, Step] { return !ScenarioPreview || Step == ESetupStep::Scenario; })
            .OnClicked_Lambda([this, Step]
            {
                RegimentAudioSettings::PlayMenuSound(World, Step < SetupStep
                    ? RegimentAudioSettings::EMenuSound::Back : RegimentAudioSettings::EMenuSound::Click);
                SetSetupStep(Step);
                return FReply::Handled();
            })
            [
                SNew(STextBlock).Text(Label).Font(FCoreStyle::GetDefaultFontStyle("Bold", 16))
                .ColorAndOpacity_Lambda([this, Step]
                {
                    return FSlateColor(SetupStep == Step ? DarkInk : Paper);
                })
            ];
        SetupStepButtons.Add(Button);
        Steps->AddSlot().FillWidth(1.f).Padding(0, 0, 6, 0)[Button];
    };
    AddStep(ESetupStep::Scenario, LOCTEXT("ScenarioStep", "Сценарий"));
    AddStep(ESetupStep::Battlefield, LOCTEXT("BattlefieldStep", "Карта и цель"));
    AddStep(ESetupStep::Armies, LOCTEXT("ArmiesStep", "Армии"));
    AddStep(ESetupStep::Deployment, LOCTEXT("DeploymentStep", "Расстановка"));
    AddStep(ESetupStep::Launch, LOCTEXT("LaunchStep", "Запуск"));
    return Steps;
}

TSharedRef<SWidget> SRegimentMissionHud::MakeFactionTab()
{
    using namespace MissionHudSlate;
    const auto FactionPicker = [this](bool bBlue, const FText& Label, const FSlateColor& Color)
    {
        return MakeFactionPicker(Label, Color, TAttribute<FText>::CreateLambda([this, bBlue]
            {
                const FRegimentEraDefinition* Era = RegimentEraCatalog::Find(Draft.Era.Id);
                if (Era)
                {
                    const FString& Id = bBlue ? Draft.Era.BlueFaction : Draft.Era.OrangeFaction;
                    if (const FRegimentEraFaction* Faction = RegimentEraCatalog::FindFaction(*Era, FStringView(Id)))
                        return FText::FromString(Faction->Name);
                }
                return LOCTEXT("NoFaction", "Без фракции");
            }),
            FOnGetContent::CreateSP(this, &SRegimentMissionHud::MakeFactionMenu, bBlue),
            TAttribute<bool>::CreateLambda([this] { return Draft.Era.IsSet(); }));
    };

    const auto Team = [this, &FactionPicker](int32 Index, const FText& Heading, const FSlateColor& Color)
    {
        const auto Loadout = [this, Index]() -> FMissionTimeLoadout& { return Draft.Era.TimeLoadouts[Index]; };
        const auto Rings = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4.f, 4.f));
        const FText RingNames[] = {LOCTEXT("TimeRingNone", "Без перстня"), LOCTEXT("TimeRingPower", "Силы"),
            LOCTEXT("TimeRingRange", "Указания"), LOCTEXT("TimeRingArea", "Воплощения")};
        const FText RingDescriptions[] = {
            LOCTEXT("TimeRingNoneHelp", "Заклинания используют базовые параметры."),
            LOCTEXT("TimeRingPowerHelp", "Перстень силы: +1 к силе за 2 маны."),
            LOCTEXT("TimeRingRangeHelp", "Перстень указания: +5 шагов к дальности за 1 ману."),
            LOCTEXT("TimeRingAreaHelp", "Перстень воплощения: +3 шага длины или +1 шаг ширины за 1 ману.")};
        for (int32 Choice = 0; Choice < UE_ARRAY_COUNT(RingNames); ++Choice)
        {
            const auto Ring = static_cast<battle::TimeRing>(Choice);
            Rings->AddSlot()
            [
                MakeControl(RingNames[Choice], RingDescriptions[Choice], 105.f, 31.f,
                    TAttribute<FSlateColor>::CreateLambda([Loadout, Ring]
                    {
                        return FSlateColor(Loadout().Ring == Ring ? SelectedTint : ControlTint);
                    }),
                    FOnClicked::CreateLambda([this, Loadout, Ring]
                    {
                        Loadout().Ring = Ring;
                        ClearPresetNotice();
                        return FReply::Handled();
                    }), true)
            ];
        }
        const auto CommanderChoices = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4.f, 4.f));
        const FText CommanderNames[] = {LOCTEXT("OrcWarchiefChoice", "Вождь с двумя топорами"),
            LOCTEXT("MountedOrcCommanderChoice", "Конный военачальник")};
        const FText CommanderHelp[] = {LOCTEXT("OrcWarchiefChoiceHelp", "Пеший герой с большим запасом здоровья."),
            LOCTEXT("MountedOrcCommanderChoiceHelp", "Конный командующий со штабом.")};
        for (bool bMounted : {false, true})
            CommanderChoices->AddSlot()
            [
                MakeControl(CommanderNames[bMounted], CommanderHelp[bMounted], 185.f, 31.f,
                    TAttribute<FSlateColor>::CreateLambda([this, Index, bMounted]
                    {
                        return FSlateColor(Draft.Era.UsesMountedOrcCommander(Index) == bMounted ? SelectedTint : ControlTint);
                    }),
                    FOnClicked::CreateLambda([this, Index, bMounted]
                    {
                        Draft.Era.SetMountedOrcCommander(Index, bMounted);
                        ClearPresetNotice();
                        return FReply::Handled();
                    }), true)
            ];
        return SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()
            [FactionPicker(Index == 0, Heading, Color)]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)
            [
                SNew(SVerticalBox)
                .IsEnabled_Lambda([this] { return !Draft.IsReadOnly(); })
                .Visibility_Lambda([this, Index]
                {
                    const auto& Faction = Index == 0 ? Draft.Era.BlueFaction : Draft.Era.OrangeFaction;
                    return Draft.Era.Id == MagicalMedievalEraId && Faction == TEXT("orcs")
                        ? EVisibility::Visible : EVisibility::Collapsed;
                })
                + SVerticalBox::Slot().AutoHeight()
                [MakeText(LOCTEXT("OrcCommanderChoice", "Командующий орков"), 15, FSlateColor(Muted), true)]
                + SVerticalBox::Slot().AutoHeight()
                [CommanderChoices]
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)
            [
                SNew(SVerticalBox)
                .IsEnabled_Lambda([this] { return !Draft.IsReadOnly(); })
                .Visibility_Lambda([this, Index]
                {
                    const auto& Faction = Index == 0 ? Draft.Era.BlueFaction : Draft.Era.OrangeFaction;
                    return Draft.Era.Id == MagicalMedievalEraId && Faction == TEXT("elves")
                        ? EVisibility::Visible : EVisibility::Collapsed;
                })
                + SVerticalBox::Slot().AutoHeight()
                [MakeText(LOCTEXT("TimeSorceressLoadout", "Снаряжение эльфийской волшебницы"), 15, FSlateColor(Muted), true)]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 4)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)
                    [MakeText(LOCTEXT("ManaCrystalCount", "Кристаллы"), 15, FSlateColor(Muted), true)]
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        MakeField<int32>(75.f, TOptional<int32>(0), FMissionTimeLoadout::MaxCrystals,
                            LOCTEXT("ManaCrystalCost", "1 монета за кристалл. Каждый кристалл даёт 1 ману на бой."),
                            TAttribute<int32>::CreateLambda([Loadout] { return Loadout().Crystals; }),
                            SSpinBox<int32>::FOnValueChanged::CreateLambda([this, Loadout](int32 Value)
                            {
                                Loadout().Crystals = Value;
                                ClearPresetNotice();
                            }))
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight()
                [Rings]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 4)
                [
                    SNew(SCheckBox)
                    .IsChecked_Lambda([Loadout] { return Loadout().bSkiff ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
                    .OnCheckStateChanged_Lambda([this, Loadout](ECheckBoxState State)
                    {
                        Loadout().bSkiff = State == ECheckBoxState::Checked;
                        ClearPresetNotice();
                    })
                    [MakeText(LOCTEXT("TimeSkiffLoadout", "Летучая ладья · 30 монет"), 15, FSlateColor(Muted), true)]
                ]
            ];
    };
    return SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Top).Padding(0, 0, 16, 0)
        [Team(0, LOCTEXT("BlueFaction", "Фракция синих"), FSlateColor(Blue))]
        + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Top)
        [Team(1, LOCTEXT("OrangeFaction", "Фракция оранжевых"), FSlateColor(Orange))];
}

TSharedRef<SWidget> SRegimentMissionHud::MakeStaffEraMenu()
{
    FMenuBuilder Menu(true, nullptr);
    const auto AddEra = [this, &Menu](const FString& Id, const FText& Name)
    {
        Menu.AddMenuEntry(Name, FText::GetEmpty(), FSlateIcon(),
            FUIAction(FExecuteAction::CreateSP(this, &SRegimentMissionHud::ChooseStaffEra, Id),
                FCanExecuteAction(), FIsActionChecked::CreateLambda([bSelected = Id == Draft.Era.Id] { return bSelected; })),
            NAME_None, EUserInterfaceActionType::RadioButton);
    };
    for (const auto& Era : RegimentEraCatalog::All())
        AddEra(Era.Id, RegimentGameModules::Name(Era.Id));
    AddEra(FString(), LOCTEXT("StaffPracticeRules", "Полигон без фракций"));
    return Menu.MakeWidget();
}

TSharedRef<SWidget> SRegimentMissionHud::MakeFactionMenu(bool bBlue)
{
    FMenuBuilder Menu(true, nullptr);
    if (const FRegimentEraDefinition* Era = RegimentEraCatalog::Find(Draft.Era.Id))
    {
        const FString& Selected = bBlue ? Draft.Era.BlueFaction : Draft.Era.OrangeFaction;
        for (const FRegimentEraFaction& Faction : Era->Factions)
        {
            Menu.AddMenuEntry(FText::FromString(Faction.Name), FText::GetEmpty(), FSlateIcon(),
                FUIAction(FExecuteAction::CreateSP(this, &SRegimentMissionHud::ChooseFaction, bBlue, Faction.Id),
                    FCanExecuteAction(), FIsActionChecked::CreateLambda([bSelected = Faction.Id == Selected] { return bSelected; })),
                NAME_None, EUserInterfaceActionType::RadioButton);
        }
    }
    return Menu.MakeWidget();
}

TSharedRef<SWidget> SRegimentMissionHud::MakeObjectiveControls()
{
    using namespace MissionHudSlate;
    const auto Choices = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(8.f, 6.f));
    const EMissionGoal Goals[] = {EMissionGoal::Eliminate, EMissionGoal::Crossing,
        EMissionGoal::ReserveExercise, EMissionGoal::HillHold, EMissionGoal::HillDefense};
    for (EMissionGoal Goal : Goals)
    {
        Choices->AddSlot()
        [
            MakeControl(GoalName(Goal), GoalDescription(Goal), IsCrestObjective(Goal) ? 190.f : 151.f, 35.f,
                TAttribute<FSlateColor>::CreateLambda([this, Goal]
                {
                    return FSlateColor(Draft.Objective.Goal == Goal ? SelectedTint : ControlTint);
                }),
                FOnClicked::CreateLambda([this, Goal]
                {
                    Draft.Objective.Goal = Goal;
                    if (IsCrestObjective(Goal))
                        Draft.Objective.TimeLimitSeconds = FMath::Max(Draft.Objective.TimeLimitSeconds, MissionHillHoldSeconds);
                    ClearPresetNotice();
                    return FReply::Handled();
                }), true)
        ];
    }

    const auto Teams = SNew(SHorizontalBox);
    for (int32 Team = 0; Team < 2; ++Team)
    {
        const FText Label = Team == 0 ? LOCTEXT("BlueForCrossing", "Синие") : LOCTEXT("OrangeForCrossing", "Оранжевые");
        Teams->AddSlot().AutoWidth().Padding(0, 0, 6, 0)
        [
            MakeControl(Label, LOCTEXT("SelectCrossingTeam", "Выбрать сторону, которая должна пройти переправу"),
                142.f, 35.f, TAttribute<FSlateColor>::CreateLambda([this, Team]
                {
                    return FSlateColor(Draft.Objective.CrossingTeam == Team ? SelectedTint : ControlTint);
                }),
                FOnClicked::CreateLambda([this, Team]
                {
                    Draft.Objective.CrossingTeam = Team;
                    ClearPresetNotice();
                    return FReply::Handled();
                }), true)
        ];
    }

    const auto CrossingVisibility = [this]
    {
        return Draft.Objective.Goal == EMissionGoal::Crossing ? EVisibility::Visible : EVisibility::Collapsed;
    };
    const auto Label = [](const FText& Text) { return MakeText(Text, 15, FSlateColor(Muted), true); };
    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
        [Choices]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 14)
        [
            SNew(STextBlock)
            .Text_Lambda([this] { return GoalDescription(Draft.Objective.Goal); })
            .WrapTextAt(610.f)
            .Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
            .ColorAndOpacity(FSlateColor(Muted))
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
            [Label(LOCTEXT("ObjectiveTime", "Время в бою, с"))]
            + SHorizontalBox::Slot().AutoWidth()
            [
                MakeField<int32>(90.f, TAttribute<TOptional<int32>>::CreateLambda([this]() -> TOptional<int32>
                    {
                        return IsCrestObjective(Draft.Objective.Goal) ? MissionHillHoldSeconds : MissionMinTimeLimit;
                    }), MissionMaxTimeLimit, LOCTEXT("ObjectiveTimeHelp", "Отведённое на цель время в секундах"),
                    TAttribute<int32>::CreateLambda([this] { return Draft.Objective.TimeLimitSeconds; }),
                    SSpinBox<int32>::FOnValueChanged::CreateLambda([this](int32 Value)
                    {
                        Draft.Objective.TimeLimitSeconds = Value;
                        ClearPresetNotice();
                    }))
            ]
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
        [
            SNew(SHorizontalBox)
            .Visibility_Lambda(CrossingVisibility)
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
            [Label(LOCTEXT("CrossingTeam", "Сторона"))]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 20, 0)
            [Teams]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
            [Label(LOCTEXT("CrossingRequired", "Полков для цели"))]
            + SHorizontalBox::Slot().AutoWidth()
            [
                MakeField<int32>(74.f, 1, MissionMaxRegimentsPerTeam,
                    LOCTEXT("CrossingRequiredHelp", "Сколько полков выбранной стороны должны пройти переправу"),
                    TAttribute<int32>::CreateLambda([this] { return Draft.Objective.RequiredRegiments; }),
                    SSpinBox<int32>::FOnValueChanged::CreateLambda([this](int32 Value)
                    {
                        Draft.Objective.RequiredRegiments = Value;
                        ClearPresetNotice();
                    }))
            ]
        ]
        + SVerticalBox::Slot().AutoHeight()
        [
            SNew(SHorizontalBox)
            .Visibility_Lambda(CrossingVisibility)
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
            [Label(LOCTEXT("CrossingPoint", "Переправа"))]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)
            [
                SNew(SBox)
                .Visibility_Lambda([this] { return battle::MarchCrossingsFor(Draft.Terrain).size() > 1
                    ? EVisibility::Visible : EVisibility::Collapsed; })
                [
                    MakeField<int32>(74.f, 1, TAttribute<TOptional<int32>>::CreateLambda([this]() -> TOptional<int32>
                        {
                            return FMath::Max(1, int32(battle::MarchCrossingsFor(Draft.Terrain).size()));
                        }),
                        LOCTEXT("CrossingPointHelp", "Номер переправы на карте"),
                        TAttribute<int32>::CreateLambda([this] { return Draft.Objective.Crossing + 1; }),
                        SSpinBox<int32>::FOnValueChanged::CreateLambda([this](int32 Value)
                        {
                            Draft.Objective.Crossing = Value - 1;
                            ClearPresetNotice();
                        }))
                ]
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
            [
                MakeText(TAttribute<FText>::CreateLambda([this]
                {
                    if (Draft.Terrain == battle::MarchTerrain::StirlingBridge)
                        return LOCTEXT("StirlingCrossingName", "Стерлингский мост");
                    const auto Crossings = battle::MarchCrossingsFor(Draft.Terrain);
                    if (Crossings.empty())
                        return FText::GetEmpty();
                    const int32 Index = FMath::Clamp(Draft.Objective.Crossing, 0, int32(Crossings.size()) - 1);
                    return FText::Format(LOCTEXT("CrossingPointY", "Y = {0} м"), FText::AsNumber(Crossings[Index].y));
                }), 15, FSlateColor(Muted))
            ]
        ];
}

static void FillBriefingSources(const TSharedPtr<SVerticalBox>& BriefingSources, const TArray<FString>& Sources)
{
    using namespace MissionHudSlate;
    if (!BriefingSources)
        return;
    BriefingSources->ClearChildren();
    for (const FString& Source : Sources)
    {
        const FText UrlText = FText::FromString(Source);
        bool bCanOpen = Source.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase) && Source.Len() > 8;
        for (TCHAR Character : Source)
            bCanOpen &= !FChar::IsControl(Character) && !FChar::IsWhitespace(Character);
        if (bCanOpen)
        {
            FText LinkLabel = UrlText;
            if (Source.StartsWith(TEXT("https://portal.historicenvironment.scot/"), ESearchCase::IgnoreCase))
            {
                if (Source.EndsWith(TEXT(",BTL28")))
                    LinkLabel = LOCTEXT("HistoricalBattleInventory", "Реестр поля сражения (BTL28)");
                else if (Source.EndsWith(TEXT(",SM8264")))
                    LinkLabel = LOCTEXT("HistoricalBridgeRecord", "Средневековый мост (SM8264)");
            }
            BriefingSources->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(0, 0, 0, 4)
            [
                SNew(SHyperlink)
                .Text(LinkLabel)
                .ToolTipText(UrlText)
                .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                .OnNavigate_Lambda([Source] { FPlatformProcess::LaunchURL(*Source, nullptr, nullptr); })
            ];
        }
        else
        {
            BriefingSources->AddSlot().AutoHeight().Padding(0, 0, 0, 4)
            [
                SNew(STextBlock).Text(UrlText).AutoWrapText(true).ColorAndOpacity(Muted)
                .Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
            ];
        }
    }
}

static TSharedRef<SWidget> MakeBriefingSources(TSharedPtr<SExpandableArea>& Area, TSharedPtr<SVerticalBox>& Links)
{
    using namespace MissionHudSlate;
    return SAssignNew(Area, SExpandableArea)
        .InitiallyCollapsed(true)
        .Visibility_Lambda([&Links]
        {
            return Links && Links->GetChildren()->Num() > 0 ? EVisibility::Visible : EVisibility::Collapsed;
        })
        .HeaderContent()
        [MakeText(LOCTEXT("BriefingSources", "Источники"), 14, FSlateColor(Brass), true)]
        .BodyContent()
        [SAssignNew(Links, SVerticalBox)];
}

void SRegimentMissionHud::RefreshScenarioBriefing()
{
    const auto& Preset = PreviewedPreset();
    ScenarioBriefingMap.Reset();
    if (Preset.IsReadOnly() || !Preset.Sources.IsEmpty() || !Preset.PaintedTerrain.IsEmpty())
    {
        FText Error;
        ScenarioBriefingMap = BuildMissionAuthoringPreview(Preset, Error);
    }
    if (ScenarioBriefingArt)
        ScenarioBriefingArt->SetContent(MissionHudSlate::MakeBriefingArt(ScenarioBriefingMap,
            Preset.HistoricalIdentity.IsValid()));
    ScenarioBriefingHistory = MissionHudSlate::BuildBriefingHistory(Preset);
    FillBriefingSources(BriefingSources, Preset.Sources);
    if (ScenarioSourcesArea)
        ScenarioSourcesArea->SetExpanded(false);
    if (ScenarioBriefingScroll)
        ScenarioBriefingScroll->ScrollToStart();
    Invalidate(EInvalidateWidgetReason::Layout);
}

TSharedRef<SWidget> SRegimentMissionHud::MakeScenarioStep()
{
    using namespace MissionHudSlate;
    return SNew(SHorizontalBox)
        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 17, 0)
        [
            SNew(SBox).WidthOverride(196.f)[MakeScenarioEras()]
        ]
        + SHorizontalBox::Slot().FillWidth(.76f).Padding(0, 0, 16, 0)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 9)
            [
                SAssignNew(ScenarioSearch, SSearchBox)
                .Style(&AtlasSearchStyle())
                .HintText(LOCTEXT("SearchScenarios", "Найти битву"))
                .DelayChangeNotificationsWhileTyping(false)
                .OnTextChanged(this, &SRegimentMissionHud::ChangeScenarioSearch)
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
            [MakeScenarioFilters()]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
            [
                MakeText(TAttribute<FText>::CreateLambda([this] { return ScenarioResultCount; }),
                    13, FSlateColor(Muted))
            ]
            + SVerticalBox::Slot().FillHeight(1.f)
            [
                SNew(SScrollBox)
                + SScrollBox::Slot().Padding(0, 0, 8, 0)
                [SAssignNew(ScenarioList, SVerticalBox)]
            ]
        ]
        + SHorizontalBox::Slot().FillWidth(1.24f)
        [
            SNew(SBorder).BorderImage(&AtlasBriefing).Padding(FMargin(22, 16))
            [
                SAssignNew(ScenarioBriefingScroll, SScrollBox)
                + SScrollBox::Slot().Padding(0, 0, 12, 12)
                [
                    MainMenuSlate::Heading(TAttribute<FText>::CreateLambda([this]
                    {
                        return FText::FromString(PreviewedPreset().Name);
                    }), 33.f)
                ]
                + SScrollBox::Slot().Padding(0, 0, 0, 13)
                [SAssignNew(ScenarioBriefingArt, SBox)]
                + SScrollBox::Slot().Padding(0, 5, 12, 4)
                [MakeText(LOCTEXT("ScenarioGoal", "Ваша цель"), 17, FSlateColor(Ink), true)]
                + SScrollBox::Slot().Padding(0, 0, 12, 8)
                [Readout(TAttribute<FText>::CreateLambda([this] { return MissionInstruction(PreviewedPreset()); }))]
                + SScrollBox::Slot().Padding(0, 0, 12, 6)
                [Readout(TAttribute<FText>::CreateLambda([this] { return PlayerBriefing(PreviewedPreset()); }))]
                + SScrollBox::Slot().Padding(0, 5, 12, 14)
                [
                    SNew(SBox)
                    .Visibility_Lambda([this]
                    {
                        return ScenarioBriefingHistory.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
                    })
                    [MakeBriefingHistory(TAttribute<FText>::CreateLambda([this] { return ScenarioBriefingHistory; }))]
                ]
                + SScrollBox::Slot().Padding(0, 0, 12, 7)
                [
                    SNew(SExpandableArea)
                    .InitiallyCollapsed(true)
                    .Visibility_Lambda([this]
                    {
                        return PreviewedPreset().Objective.Goal == EMissionGoal::Eliminate
                            ? EVisibility::Visible : EVisibility::Collapsed;
                    })
                    .HeaderContent()
                    [MakeText(LOCTEXT("EliminationRules", "Как определяется победитель"), 14, FSlateColor(Brass), true)]
                    .BodyContent()
                    [Readout(GoalDescription(EMissionGoal::Eliminate))]
                ]
                + SScrollBox::Slot().Padding(0, 0, 12, 8)
                [
                    SNew(SVerticalBox)
                    .Visibility_Lambda([this]
                    {
                        return PreviewedPreset().IsReadOnly() ? EVisibility::Collapsed : EVisibility::Visible;
                    })
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 5)
                    [Readout(TAttribute<FText>::CreateLambda([this] { return BriefingField(PreviewedPreset()); }))]
                    + SVerticalBox::Slot().AutoHeight()
                    [Readout(TAttribute<FText>::CreateLambda([this] { return BriefingStrength(PreviewedPreset()); }))]
                ]
                + SScrollBox::Slot().Padding(0, 0, 12, 10)
                [
                    SNew(SBox)
                    .Visibility_Lambda([this]
                    {
                        return PreviewedPreset().StartsInBattle() ? EVisibility::Collapsed : EVisibility::Visible;
                    })
                    [Readout(TAttribute<FText>::CreateLambda([this] { return OpeningBriefing(PreviewedPreset()); }))]
                ]
                + SScrollBox::Slot()
                [MakeBriefingSources(ScenarioSourcesArea, BriefingSources)]
            ]
        ];
}

TSharedRef<SWidget> SRegimentMissionHud::MakeScenarioEras()
{
    using namespace MissionHudSlate;
    const auto Rail = SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 9)
        [MakeText(LOCTEXT("ScenarioEras", "Эпохи"), 16, FSlateColor(AtlasAccent), true)];
    const auto AddEra = [this, &Rail](FString Id, FText Label, bool bAvailable)
    {
        Rail->AddSlot().AutoHeight().Padding(0, 0, 0, 5)
        [
            SNew(SButton)
            .ButtonStyle(&AtlasRowStyle())
            .ButtonColorAndOpacity_Lambda([this, Id]
            {
                return FSlateColor(Id == ModuleId ? AtlasSelected : AtlasSurface);
            })
            .ContentPadding(FMargin(10, 6))
            .HAlign(HAlign_Fill)
            .IsEnabled(bAvailable)
            .OnClicked(FOnClicked::CreateSP(this, &SRegimentMissionHud::SwitchScenarioEra, Id))
            [
                SNew(STextBlock).Text(Label).AutoWrapText(true).ColorAndOpacity(Ink)
                .Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
            ]
        ];
    };
    for (const FRegimentGameModule& Module : RegimentGameModules::List())
    {
        const FText Label = Module.Id == TEXT("renaissance") ? LOCTEXT("AtlasRenaissance", "Возрождение")
            : Module.Id == TEXT("sengoku") ? LOCTEXT("AtlasSengoku", "Сэнгоку") : Module.Name;
        AddEra(Module.Id, Label, Module.bAvailable);
    }
    AddEra(FString(), LOCTEXT("PracticeEntrance", "Своя битва"), true);
    return SNew(SScrollBox) + SScrollBox::Slot().Padding(0, 0, 8, 0)[Rail];
}

TSharedRef<SWidget> SRegimentMissionHud::MakeScenarioFilters()
{
    using namespace MissionHudSlate;
    const auto Filters = SNew(SHorizontalBox);
    const auto AddFilter = [this, &Filters](EScenarioFilter Filter, TAttribute<FText> Label)
    {
        Filters->AddSlot().AutoWidth().Padding(0, 0, 5, 0)
        [
            SNew(SButton)
            .ButtonStyle(&AtlasRowStyle())
            .ButtonColorAndOpacity_Lambda([this, Filter]
            {
                return FSlateColor(Filter == ScenarioFilter ? AtlasSelected : AtlasSurface);
            })
            .ContentPadding(FMargin(9, 5))
            .OnClicked_Lambda([this, Filter]
            {
                ScenarioFilter = Filter;
                RebuildScenarioList();
                RegimentAudioSettings::PlayMenuSound(World, RegimentAudioSettings::EMenuSound::Click);
                return FReply::Handled();
            })
            [MakeText(Label, 14, FSlateColor(Ink), true)]
        ];
    };
    AddFilter(EScenarioFilter::All, LOCTEXT("AllScenarios", "Все"));
    AddFilter(EScenarioFilter::Historical, TAttribute<FText>::CreateLambda([this]
    {
        return ModuleId == MagicalMedievalEraId ? LOCTEXT("ChronicleScenarios", "По хроникам")
            : LOCTEXT("HistoricalScenarios", "Исторические");
    }));
    AddFilter(EScenarioFilter::Saved, LOCTEXT("OwnScenarios", "Мои"));
    return Filters;
}

TSharedRef<SWidget> SRegimentMissionHud::MakeBattlefieldStep()
{
    using namespace MissionHudSlate;
    return SNew(SHorizontalBox)
        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 24, 0)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
            [MakeText(LOCTEXT("TerrainLabel", "Карта"), 22, FSlateColor(Ink), true)]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 15)
            [MakeTerrainSelector()]
            + SVerticalBox::Slot().AutoHeight()
            [MakeFieldSizeControls()]
        ]
        + SHorizontalBox::Slot().FillWidth(1.f)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
            [MakeText(LOCTEXT("GoalLabel", "Цель миссии"), 22, FSlateColor(Ink), true)]
            + SVerticalBox::Slot().AutoHeight()
            [MakeObjectiveControls()]
        ];
}

TSharedRef<SWidget> SRegimentMissionHud::MakeLaunchStep()
{
    using namespace MissionHudSlate;
    const auto StartOption = [this](bool bDirect, FText Label)
    {
        return SNew(SBox)
            .IsEnabled_Lambda([this, bDirect]
            {
                return bDirect || (Draft.Objective.Goal == EMissionGoal::Eliminate && Draft.PaintedTerrain.IsEmpty());
            })
            [
                MakeControl(Label, Label, bDirect ? 206.f : 245.f, 42.f,
                    TAttribute<FSlateColor>::CreateLambda([this, bDirect]
                    {
                        return FSlateColor(Draft.StartsInBattle() == bDirect ? SelectedTint : ControlTint);
                    }),
                    FOnClicked::CreateLambda([this, bDirect]
                    {
                        if (!Draft.IsReadOnly())
                        {
                            Draft.bDirectDeployment = bDirect;
                            ClearPresetNotice();
                        }
                        return FReply::Handled();
                    }), true)
            ];
    };

    return SNew(SHorizontalBox)
        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 28, 0)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
            [MakeText(LOCTEXT("OpeningMode", "Способ начала"), 22, FSlateColor(Ink), true)]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 9)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
                [StartOption(false, LOCTEXT("StartWithMarch", "Поход и обнаружение"))]
                + SHorizontalBox::Slot().AutoWidth()
                [StartOption(true, LOCTEXT("StartWithDeployment", "Бой на позициях"))]
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 22)
            [
                SNew(SBox).WidthOverride(602.f)
                [Readout(TAttribute<FText>::CreateLambda([this]
                {
                    if (!Draft.PaintedTerrain.IsEmpty())
                        return LOCTEXT("PaintedTerrainStartsInBattle", "Добавленные области доступны в бою с заданных позиций.");
                    if (Draft.Objective.Goal != EMissionGoal::Eliminate)
                        return LOCTEXT("RequiresDeployment", "Для этой цели бой начинается с заданных позиций.");
                    return Draft.bDirectDeployment
                        ? LOCTEXT("DeploymentHelp", "Полки начинают бой на позициях из шага «Расстановка».")
                        : OpeningBriefing(Draft);
                }))]
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16)
            [MakeTacticalOptions()]
        ]
        + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Top)
        [
            SNew(SBorder).BorderImage(&RosterRow).Padding(FMargin(21, 17))
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
                [MakeText(LOCTEXT("BattleSummary", "Параметры боя"), 22, FSlateColor(Ink), true)]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [Readout(TAttribute<FText>::CreateLambda([this]
                {
                    return BriefingField(Draft);
                }))]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [Readout(TAttribute<FText>::CreateLambda([this] { return MissionInstruction(Draft); }))]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [Readout(TAttribute<FText>::CreateLambda([this] { return OpeningBriefing(Draft); }))]
                + SVerticalBox::Slot().AutoHeight()
                [Readout(TAttribute<FText>::CreateLambda([this]
                {
                    int32 BlueCount = 0, OrangeCount = 0;
                    for (int32 Index = 0; Index < Draft.Roster.Num(); ++Index)
                        if (Draft.Roster[Index].bEnabled)
                            ++(MissionTeam(Index) == 0 ? BlueCount : OrangeCount);
                    return FText::Format(LOCTEXT("SummaryRegiments", "Полки · синие {0} · оранжевые {1}"), BlueCount, OrangeCount);
                }))]
            ]
        ];
}

TSharedRef<SWidget> SRegimentMissionHud::MakeTacticalOptions()
{
    using namespace MissionHudSlate;
    const auto Checkbox = [this](FText Caption, FText Tooltip, bool FMissionPreset::*Option)
    {
        return SNew(SCheckBox)
            .IsChecked_Lambda([this, Option] { return Draft.*Option ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
            .IsEnabled_Lambda([this, Option]
            {
                if (Option == &FMissionPreset::bRiskyVolley)
                    return Draft.bRegimentTactics;
                return true;
            })
            .ToolTipText(Tooltip)
            .OnCheckStateChanged_Lambda([this, Option](ECheckBoxState State)
            {
                Draft.*Option = State == ECheckBoxState::Checked;
                if (!Draft.bRegimentTactics)
                    Draft.bRiskyVolley = false;
                ClearPresetNotice();
            })
            [
                MakeText(Caption, 15, FSlateColor(Ink))
            ];
    };
    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 5)
        [MakeText(LOCTEXT("TacticsHeading", "Правила боя"), 18, FSlateColor(Brass), true)]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 3)
        [Checkbox(LOCTEXT("RegimentTactics", "Полковая тактика"), LOCTEXT("RegimentTacticsHint",
            "Боевой дух, расстройство строя, направления ударов и походное построение"),
            &FMissionPreset::bRegimentTactics)]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 3)
        [Checkbox(LOCTEXT("RiskyVolley", "Стрельба по полкам в рукопашной"), LOCTEXT("RiskyVolleyHint",
            "Стрелы могут попасть и по своим. Действует для обеих сторон."),
            &FMissionPreset::bRiskyVolley)]
        + SVerticalBox::Slot().AutoHeight()
        [Checkbox(LOCTEXT("AdaptiveBattle", "Редкий пересмотр приказов"), LOCTEXT("AdaptiveBattleHint",
            "Командиры реже пересматривают планы. Появление угрозы, доставка приказа и контакт обрабатываются по событиям."),
            &FMissionPreset::bAdaptiveBattle)];
}

void SRegimentMissionHud::SetMarchPosture(bool bColumn, int32 DelaySeconds, int32 CrossingPosition)
{
    bTravelColumn = bColumn;
    MarchDeploymentSeconds = DelaySeconds;
    MarchCrossingPosition = CrossingPosition;
}

void SRegimentMissionHud::SetStatus(EMissionHudStage InStage, uint64 Selected)
{
    if (Stage == InStage && SelectedRegiment == Selected)
    {
        return;
    }
    MarchNotice = FText::GetEmpty();

    Stage = InStage;
    SelectedRegiment = Selected;
    Invalidate(EInvalidateWidgetReason::Layout);
}

TSharedRef<SWidget> SRegimentMissionHud::MakeRosterTable(int32 FirstIndex)
{
    using namespace MissionHudSlate;
    const bool bPlayer = FirstIndex == 0;
    const TSharedRef<SVerticalBox> RosterTable = SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(12, 0, 12, 7)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, ColumnGap, 0)
            [
                MakeColumnHeading(LOCTEXT("EnabledColumn", "Вкл."), EnabledWidth, HAlign_Center)
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, MissionHudSlate::ColumnGap, 0)
            [
                MissionHudSlate::MakeColumnHeading(LOCTEXT("RegimentColumn", "Полк"), MissionHudSlate::NameWidth, HAlign_Left)
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, MissionHudSlate::ColumnGap, 0)
            [
                MakeColumnHeading(TAttribute<FText>::CreateLambda([this, FirstIndex]
                {
                    const auto* Faction = RosterFaction(FirstIndex);
                    if (Faction && Draft.Era.Id == TEXT("napoleonic"))
                        return FText::FromString(Faction->Troops[int32(ERegimentEraRole::Swords)].Name);
                    return LOCTEXT("SwordsColumn", "Мечники");
                }), CountWidth, HAlign_Center, true)
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, MissionHudSlate::ColumnGap, 0)
            [MakeColumnHeading(LOCTEXT("ArchersColumn", "Стрелки"), CountWidth, HAlign_Center)]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, MissionHudSlate::ColumnGap, 0)
            [
                MakeColumnHeading(TAttribute<FText>::CreateLambda([this, FirstIndex]
                {
                    const auto* Faction = RosterFaction(FirstIndex);
                    if (Faction && (Draft.Era.Id == TEXT("napoleonic") ||
                        RegimentUsesBayonetProfile(Faction, ERegimentEraRole::Spearmen)))
                        return FText::FromString(Faction->Troops[int32(ERegimentEraRole::Spearmen)].Name);
                    return LOCTEXT("SpearmenColumn", "Копейщики");
                }), CountWidth, HAlign_Center, true)
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, MissionHudSlate::ColumnGap, 0)
            [
                MissionHudSlate::MakeColumnHeading(LOCTEXT("MountedColumn", "Всадники"), MissionHudSlate::CountWidth, HAlign_Center)
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, ColumnGap, 0)
            [
                MissionHudSlate::MakeColumnHeading(LOCTEXT("TotalColumn", "Всего"), MissionHudSlate::TotalWidth, HAlign_Center)
            ]
            + SHorizontalBox::Slot().AutoWidth()
            [MakeColumnHeading(LOCTEXT("RosterGroup", "Группа"), RosterGroupWidth, HAlign_Center, true)]
            + SHorizontalBox::Slot().AutoWidth().Padding(8, 0, 0, 0)
            [
                SNew(SBox).Visibility_Lambda([this] { return Draft.Era.IsSet() ? EVisibility::Visible : EVisibility::Collapsed; })
                [MakeColumnHeading(LOCTEXT("TroopProfileColumn", "Тип войск"), ProfileWidth, HAlign_Left)]
            ]
        ];

    for (int32 Slot = 0; Slot < MissionMaxRegimentsPerTeam; ++Slot)
    {
        const int32 Index = MissionRosterIndex(bPlayer ? 0 : 1, Slot);
        RosterTable->AddSlot().AutoHeight().Padding(0, 0, 0, 4.f)
        [
            MakeRosterRow(Index)
        ];
    }
    return RosterTable;
}

TSharedRef<SWidget> SRegimentMissionHud::MakeModulePanel()
{
    using namespace MainMenuSlate;
    FirstModuleButton = Entry(RegimentUiText::ForLanguage(
        LOCTEXT("CampaignEntrance", "Кампании"),
        LOCTEXT("CampaignEntranceEnglish", "Campaigns")),
        RegimentUiText::ForLanguage(
            LOCTEXT("CampaignModeHint", "Связанные битвы с сохранением"),
            LOCTEXT("CampaignModeHintEnglish", "Linked battles with saved progress")),
        Steel, FOnClicked::CreateLambda([this]
        {
            RegimentAudioSettings::PlayMenuSound(World, RegimentAudioSettings::EMenuSound::Click);
            ShowCampaignMenu();
            return FReply::Handled();
        }));

    return SNew(SBox).WidthOverride(1260.f).HeightOverride(694.f)
    [
        SNew(SBorder).BorderImage(&Shell).Padding(FMargin(27.f, 19.f))
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(2, 0, 0, 1)
            [Body(RegimentBrand::Subtitle(), 14, FSlateColor(Gold))]
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth()
                [Heading(RegimentBrand::Title(), 44.f)]
                + SHorizontalBox::Slot().FillWidth(1.f).HAlign(HAlign_Right).VAlign(VAlign_Center)
                [Heading(RegimentBrand::LocalTitle(), 26.f, FSlateColor(Gold))]
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(2, 0, 0, 9)
            [Body(RegimentBrand::Motto(), 16)]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
            [Rule(GoldRule)]
            + SVerticalBox::Slot().FillHeight(1.f)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 17, 0)
                [
                    SNew(SBox).WidthOverride(460.f)
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().FillHeight(1.f).Padding(0, 0, 0, 8)
                        [FirstModuleButton.ToSharedRef()]
                        + SVerticalBox::Slot().FillHeight(1.f).Padding(0, 0, 0, 8)
                        [
                            Entry(RegimentUiText::ForLanguage(
                                LOCTEXT("HistoricalBattlesEntrance", "Каталог сражений"),
                                LOCTEXT("HistoricalBattlesEntranceEnglish", "Battle Library")),
                                RegimentUiText::ForLanguage(
                                    LOCTEXT("HistoricalBattlesHint", "Сражения пяти направлений"),
                                    LOCTEXT("HistoricalBattlesHintEnglish", "Battles across five eras")),
                                Steel, FOnClicked::CreateLambda([this]
                                {
                                    RegimentAudioSettings::PlayMenuSound(World, RegimentAudioSettings::EMenuSound::Click);
                                    ShowBattleLibrary();
                                    return FReply::Handled();
                                }))
                        ]
                        + SVerticalBox::Slot().FillHeight(1.f).Padding(0, 0, 0, 8)
                        [
                            Entry(RegimentUiText::ForLanguage(
                                LOCTEXT("ArcaneEntrance", "Фэнтези"),
                                LOCTEXT("ArcaneEntranceEnglish", "Arcane")),
                                RegimentUiText::ForLanguage(
                                    LOCTEXT("ArcaneEntranceHint", "Сражения с магией"),
                                    LOCTEXT("ArcaneEntranceHintEnglish", "Battles with magic")),
                                Violet, FOnClicked::CreateSP(this, &SRegimentMissionHud::SelectModule, FString(MagicalMedievalEraId)))
                        ]
                        + SVerticalBox::Slot().FillHeight(1.f)
                        [
                            Entry(RegimentUiText::ForLanguage(
                                LOCTEXT("TutorialEntrance", "Обучение"),
                                LOCTEXT("TutorialEntranceEnglish", "Training")),
                                RegimentUiText::ForLanguage(
                                    LOCTEXT("TrainingModeHint", "Уроки командования"),
                                    LOCTEXT("TrainingModeHintEnglish", "Command lessons")),
                                Teal, FOnClicked::CreateLambda([this]
                                {
                                    RegimentAudioSettings::PlayMenuSound(World, RegimentAudioSettings::EMenuSound::Click);
                                    ShowTutorialMenu();
                                    return FReply::Handled();
                                }))
                        ]
                    ]
                ]
                + SHorizontalBox::Slot().FillWidth(1.f)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().FillHeight(1.f).Padding(0, 0, 0, 8)
                    [
                        SNew(SOverlay).Clipping(EWidgetClipping::ClipToBounds)
                        + SOverlay::Slot()
                        [FramedArt(TEXT("CampaignTable.png"))]
                        + SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(19, 0, 0, 21)
                        [
                            SNew(SBorder).BorderImage(&ArtCaption).Padding(FMargin(18, 12))
                            [
                                SNew(SVerticalBox)
                                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
                                [Heading(RegimentUiText::ForLanguage(
                                    LOCTEXT("StaffEditorTitle", "Своя битва"),
                                    LOCTEXT("StaffEditorTitleEnglish", "Custom Battle")), 39.f)]
                                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 13)
                                [Body(RegimentUiText::ForLanguage(
                                    LOCTEXT("StaffEditorHint", "Выберите эпоху и армии, расставьте полки и нарисуйте местность."),
                                    LOCTEXT("StaffEditorHintEnglish", "Choose an era and armies, deploy your regiments, and design the terrain.")), 16)]
                                + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
                                [
                                    Action(RegimentUiText::ForLanguage(
                                        LOCTEXT("StaffEditorEntrance", "Открыть редактор"),
                                        LOCTEXT("StaffEditorEntranceEnglish", "Open Editor")),
                                        FOnClicked::CreateSP(this, &SRegimentMissionHud::OpenStaffEditor), true)
                                ]
                            ]
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(SBox).HeightOverride(102.f)
                        [FramedArt(TEXT("Battlefront.png"))]
                    ]
                ]
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 16, 0, 13)
            [Rule()]
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
                [
                    Action(RegimentUiText::ForLanguage(
                        LOCTEXT("GameStatistics", "Статистика"),
                        LOCTEXT("GameStatisticsEnglish", "Statistics")), FOnClicked::CreateLambda([this]
                    {
                        if (OnShowStatistics)
                            OnShowStatistics();
                        return FReply::Handled();
                    }))
                ]
                + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
                [
                    Action(LOCTEXT("LanRoomEntrance", "Сетевая игра"), FOnClicked::CreateLambda([this]
                    {
                        if (auto* ActiveWorld = World.Get())
                            if (auto* Game = ActiveWorld->GetGameInstance<URegimentLanGameInstance>())
                                Game->OpenLanMenu();
                        return FReply::Handled();
                    }))
                ]
                + SHorizontalBox::Slot().AutoWidth()
                [RegimentAudioSettings::MakeSettingsButton(World, &RowStyle(), Steel)]
                + SHorizontalBox::Slot().FillWidth(1.f)
                [SNew(SSpacer)]
                + SHorizontalBox::Slot().AutoWidth()
                [
                    SNew(SBox).Padding(0, 0, 8, 0)
                    .Visibility_Lambda([this] { return OnSignOut ? EVisibility::Visible : EVisibility::Collapsed; })
                    [
                        Action(RegimentUiText::ForLanguage(
                            LOCTEXT("SignOut", "Выйти из аккаунта"),
                            LOCTEXT("SignOutEnglish", "Sign Out")), FOnClicked::CreateLambda([this]
                        {
                            if (OnSignOut)
                                OnSignOut();
                            return FReply::Handled();
                        }))
                    ]
                ]
                + SHorizontalBox::Slot().AutoWidth()
                [
                    Action(RegimentUiText::ForLanguage(
                        LOCTEXT("QuitGame", "Выйти"),
                        LOCTEXT("QuitGameEnglish", "Quit")), FOnClicked::CreateLambda([this]
                    {
                        if (OnQuit)
                            OnQuit();
                        return FReply::Handled();
                    }))
                ]
            ]
        ]
    ];
}

TSharedRef<SWidget> SRegimentMissionHud::MakeBattleLibrary()
{
    using namespace MainMenuSlate;
    const auto EraRows = SNew(SVerticalBox);
    FText PreviousSection;
    for (const FRegimentGameModule& Module : RegimentGameModules::List())
    {
        if (!Module.Section.IsEmpty() && !Module.Section.EqualTo(PreviousSection))
        {
            EraRows->AddSlot().AutoHeight().Padding(2, 6, 0, 5)
            [Heading(Module.Section, 21.f, FSlateColor(Gold))];
        }
        PreviousSection = Module.Section;
        const auto Button = SNew(SButton)
            .ButtonStyle(&RowStyle()).ButtonColorAndOpacity(Steel)
            .ContentPadding(FMargin(16.f, 10.f)).HAlign(HAlign_Fill)
            .IsFocusable(true).IsEnabled(Module.bAvailable)
            .OnClicked(FOnClicked::CreateSP(this, &SRegimentMissionHud::SelectModule, Module.Id))
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(0, 0, 12, 0)
                [
                    Heading(Module.Name, 23.f)
                ]
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                [
                    Body(Module.bAvailable
                        ? FText::Format(RegimentUiText::ForLanguage(
                            LOCTEXT("ModuleFactions", "Фракций: {0}"),
                            LOCTEXT("ModuleFactionsEnglish", "Factions: {0}")), Module.FactionCount)
                        : RegimentUiText::ForLanguage(
                            LOCTEXT("ModuleInDevelopment", "В разработке"),
                            LOCTEXT("ModuleInDevelopmentEnglish", "In Development")), 15)
                ]
            ];
        EraRows->AddSlot().AutoHeight().Padding(0, 0, 0, 7)[Button];
        if (!FirstEraButton && Module.bAvailable)
            FirstEraButton = Button;
    }

    const auto Content = SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1.15f).Padding(0, 0, 24, 0)
        [
            SNew(SScrollBox)
            + SScrollBox::Slot().Padding(0, 0, 9, 0)[EraRows]
        ]
        + SHorizontalBox::Slot().FillWidth(.85f)
        [
            FramedArt(WaterlooAtlasFilename, EWaterlooFrame::Library)
        ];
    return Page(RegimentUiText::ForLanguage(
        LOCTEXT("BattleLibraryTitle", "Каталог сражений"),
        LOCTEXT("BattleLibraryTitleEnglish", "Battle Library")),
        RegimentUiText::ForLanguage(
            LOCTEXT("BattleLibrarySubtitle", "Выберите эпоху, чтобы открыть её сражения и сохранённые сценарии."),
            LOCTEXT("BattleLibrarySubtitleEnglish", "Choose an era to view its battles and saved scenarios.")),
        Content, FOnClicked::CreateSP(this, &SRegimentMissionHud::BackToMainMenu), FSlateColor(Gold));
}

TSharedRef<SWidget> SRegimentMissionHud::MakeTutorialPanel()
{
    using namespace MainMenuSlate;
    const auto Lessons = RegimentMissionTutorial::Lessons();
    const auto Entries = SNew(SVerticalBox);
    for (int32 Index = 0; Index < Lessons.Num(); ++Index)
    {
        const auto Button = SNew(SButton)
            .ButtonStyle(&RowStyle())
            .ButtonColorAndOpacity_Lambda([this, Index] { return FSlateColor(
                TutorialIndex == Index ? Teal : Steel); })
            .IsFocusable(true).HAlign(HAlign_Fill).ContentPadding(FMargin(17.f, 11.f))
            .OnClicked(FOnClicked::CreateSP(this, &SRegimentMissionHud::SelectTutorial, Index))
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 15, 0)
                [MakeText(FText::AsNumber(Index + 1), 19, FSlateColor(TrainingAccent), true)]
                + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                [Heading(Lessons[Index].Name, 24.f)]
            ];
        Entries->AddSlot().AutoHeight().Padding(0, 0, 0, 8)[Button];
        if (!FirstLessonButton)
            FirstLessonButton = Button;
    }

    const auto Content = SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(.78f).Padding(0, 0, 23, 0)
        [
            SNew(SScrollBox)
            + SScrollBox::Slot().Padding(0, 0, 8, 0)[Entries]
        ]
        + SHorizontalBox::Slot().FillWidth(1.22f)
        [
            SNew(SBorder).BorderImage(&Section).Padding(FMargin(26.f, 23.f))
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 15)
                [
                    SNew(SBox).HeightOverride(118.f)
                    [FramedArt(WaterlooAtlasFilename, EWaterlooFrame::Tutorial)]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    Heading(TAttribute<FText>::CreateLambda([this, Lessons]
                    {
                        return Lessons.IsValidIndex(TutorialIndex) ? Lessons[TutorialIndex].Name : FText::GetEmpty();
                    }), 38.f)
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 15)
                [
                    Body(TAttribute<FText>::CreateLambda([this, Lessons]
                    {
                        return Lessons.IsValidIndex(TutorialIndex) ? Lessons[TutorialIndex].Description : FText::GetEmpty();
                    }), 20)
                ]
                + SVerticalBox::Slot().FillHeight(1.f)
                [
                    SNew(SScrollBox)
                    + SScrollBox::Slot().Padding(0, 9, 8, 0)
                    [
                        Body(TAttribute<FText>::CreateLambda([this, Lessons]
                        {
                            if (!Lessons.IsValidIndex(TutorialIndex))
                                return FText::GetEmpty();
                            switch (Lessons[TutorialIndex].Id)
                            {
                            case ERegimentTutorial::Infantry:
                                return LOCTEXT("InfantryLessonOutline", "Повести полк за собой\nПровести колонну через мост\nРазвернуть линию для стрельбы\nАтаковать и отвести полк");
                            case ERegimentTutorial::Cavalry:
                                return LOCTEXT("CavalryLessonOutline", "Выбрать офицера на карте\nАтаковать с фланга и с тыла\nОтвести конницу\nРазвернуть резерв для стрельбы");
                            case ERegimentTutorial::Artillery:
                                return LOCTEXT("ArtilleryLessonOutline", "Занять место у орудия\nНавести пушку и поразить дальнюю цель");
                            case ERegimentTutorial::Command:
                                return LOCTEXT("CommandLessonOutline", "Принять командование группой и армией\nОткрыть панели приказов\nПередать приказы подчинённым");
                            case ERegimentTutorial::Mage:
                                return LOCTEXT("MageLessonOutline", "Открыть книгу мага огня\nПроверить цену и дальность\nПоразить отряд огненным шаром");
                            case ERegimentTutorial::Dragon:
                                return LOCTEXT("DragonLessonOutline", "Взять управление драконом\nПодняться и пролететь к отметке\nПоразить отряд огненным дыханием");
                            case ERegimentTutorial::Charge:
                                return LOCTEXT("ChargeLessonOutline", "Выбрать цель приказом 4\nРазогнать тяжёлую конницу по прямой\nУдарить по шеренге и вывести полк из боя");
                            case ERegimentTutorial::Heroism:
                                return LOCTEXT("HeroismLessonOutline", "Проверить влияние офицера на полк\nОтдать голосовой приказ\nУкрепить два полка «Стеной щитов»");
                            default:
                                return FText::GetEmpty();
                            }
                        }), 17)
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 12)
                [
                    Body(TAttribute<FText>::CreateLambda([this] { return TutorialNotice; }), 16, FSlateColor(Orange))
                ]
                + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
                [
                    Action(LOCTEXT("StartLesson", "Начать урок"),
                        FOnClicked::CreateSP(this, &SRegimentMissionHud::LaunchTutorial), true)
                ]
            ]
        ];

    return Page(RegimentUiText::ForLanguage(LOCTEXT("TutorialMenu", "Обучение"), LOCTEXT("TutorialMenuEnglish", "Training")),
        RegimentUiText::ForLanguage(
            LOCTEXT("TutorialSubtitle", "Выберите урок и посмотрите, какие действия в нём отрабатываются."),
            LOCTEXT("TutorialSubtitleEnglish", "Choose a lesson to see which skills it covers.")),
        Content, FOnClicked::CreateSP(this, &SRegimentMissionHud::BackToMainMenu), FSlateColor(TrainingAccent));
}

FReply SRegimentMissionHud::SelectTutorial(int32 Index)
{
    TutorialIndex = Index;
    TutorialNotice = FText::GetEmpty();
    RegimentAudioSettings::PlayMenuSound(World, RegimentAudioSettings::EMenuSound::Click);
    return FReply::Handled();
}

FReply SRegimentMissionHud::LaunchTutorial()
{
    const auto Lessons = RegimentMissionTutorial::Lessons();
    TutorialNotice = FText::GetEmpty();
    if (Stage != EMissionHudStage::Tutorials || !Lessons.IsValidIndex(TutorialIndex) || !OnStartTutorial)
        return FReply::Handled();
    OnStartTutorial(Lessons[TutorialIndex].Id);
    RegimentAudioSettings::PlayMenuSound(World, TutorialNotice.IsEmpty()
        ? RegimentAudioSettings::EMenuSound::Confirm : RegimentAudioSettings::EMenuSound::Error);
    return FReply::Handled();
}

FText SRegimentMissionHud::CampaignStageStatus(int32 Campaign, int32 Mission) const
{
    if (OnCampaignComplete && OnCampaignComplete(Campaign, Mission))
        return LOCTEXT("CampaignReplay", "Пройдено");
    if (OnCampaignUnlocked && OnCampaignUnlocked(Campaign, Mission))
        return LOCTEXT("CampaignAvailable", "Доступно");
    return LOCTEXT("CampaignLocked", "Требуется победа");
}

FText SRegimentMissionHud::GetCampaignNotice() const
{
    if (!CampaignNotice.IsEmpty())
        return CampaignNotice;
    if (OnCampaignSavePending && OnCampaignSavePending())
        return LOCTEXT("CampaignSavePending", "Не удалось сохранить прогресс на диск. Игра повторит попытку сохранения.");
    return FText::GetEmpty();
}

TSharedRef<SWidget> SRegimentMissionHud::MakeCampaignPanel()
{
    using namespace MainMenuSlate;
    const auto& Routes = RegimentHistoricalCampaign::Catalog();
    const auto RouteList = SNew(SVerticalBox);
    const auto StageLists = SNew(SWidgetSwitcher)
        .WidgetIndex_Lambda([this] { return CampaignIndex; });

    for (int32 Campaign = 0; Campaign < Routes.Num(); ++Campaign)
    {
        const auto& Route = Routes[Campaign];
        const auto RouteButton = SNew(SButton)
            .ButtonStyle(&RowStyle())
            .ButtonColorAndOpacity_Lambda([this, Campaign] { return FSlateColor(
                CampaignIndex == Campaign ? ActiveSteel : Steel); })
            .IsFocusable(true).HAlign(HAlign_Fill).ContentPadding(FMargin(16.f, 12.f))
            .OnClicked_Lambda([this, Campaign]
            {
                CampaignIndex = Campaign;
                CampaignNotice = FText::GetEmpty();
                RegimentAudioSettings::PlayMenuSound(World, RegimentAudioSettings::EMenuSound::Click);
                return FReply::Handled();
            })
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 5)
                [
                    Heading(Route.Title, 23.f)
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    Body(TAttribute<FText>::CreateLambda([this, Campaign, Count = Route.Stages.Num()]
                    {
                        int32 Completed = 0;
                        if (OnCampaignComplete)
                            for (int32 StageIndex = 0; StageIndex < Count; ++StageIndex)
                                Completed += OnCampaignComplete(Campaign, StageIndex) ? 1 : 0;
                        return FText::Format(LOCTEXT("CampaignProgress", "Пройдено {0} из {1}"), Completed, Count);
                    }), 15)
                ]
            ];
        if (!FirstCampaignButton)
            FirstCampaignButton = RouteButton;
        RouteList->AddSlot().AutoHeight().Padding(0, 0, 0, 8)[RouteButton];

        const auto Stages = SNew(SVerticalBox);
        for (int32 Mission = 0; Mission < Route.Stages.Num(); ++Mission)
        {
            const auto StageContent = [this, Campaign, Mission, &Route](bool bLocked)
            {
                return SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
                    [
                        SNew(SBox).WidthOverride(25.f)
                        [MakeText(FText::AsNumber(Mission + 1), 16, FSlateColor(bLocked ? Silver : Gold), true)]
                    ]
                    + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(0, 0, 8, 0)
                    [
                        SNew(STextBlock).Text(Route.Stages[Mission].Label).AutoWrapText(true)
                        .ColorAndOpacity(bLocked ? Silver : Paper)
                        .Font(FCoreStyle::GetDefaultFontStyle("Bold", 17))
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                    [
                        Body(TAttribute<FText>::CreateLambda([this, Campaign, Mission]
                            { return CampaignStageStatus(Campaign, Mission); }), 14)
                    ];
            };
            Stages->AddSlot().AutoHeight().Padding(0, 0, 0, 6)
            [
                SNew(SWidgetSwitcher)
                .WidgetIndex_Lambda([this, Campaign, Mission]
                    { return OnCampaignUnlocked && OnCampaignUnlocked(Campaign, Mission) ? 0 : 1; })
                + SWidgetSwitcher::Slot()
                [
                    SNew(SButton)
                    .ButtonStyle(&RowStyle()).ButtonColorAndOpacity(Steel)
                    .ContentPadding(FMargin(12.f, 9.f)).HAlign(HAlign_Fill).IsFocusable(true)
                    .OnClicked(FOnClicked::CreateSP(this, &SRegimentMissionHud::PreviewCampaignStage, Campaign, Mission))
                    [StageContent(false)]
                ]
                + SWidgetSwitcher::Slot()
                [
                    SNew(SBorder).BorderImage(&LockedStage).Padding(FMargin(12.f, 9.f))
                    .Visibility(EVisibility::HitTestInvisible)
                    [StageContent(true)]
                ]
            ];
        }
        StageLists->AddSlot()
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
            [Heading(Route.Title, 34.f)]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16)
            [Body(Route.Description, 16)]
            + SVerticalBox::Slot().FillHeight(1.f)
            [
                SNew(SScrollBox)
                + SScrollBox::Slot().Padding(0, 0, 10, 0)[Stages]
            ]
        ];
    }

    const auto Content = SNew(SVerticalBox)
        + SVerticalBox::Slot().FillHeight(1.f)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(.7f).Padding(0, 0, 22, 0)
            [
                SNew(SScrollBox)
                + SScrollBox::Slot().Padding(0, 0, 8, 0)[RouteList]
            ]
            + SHorizontalBox::Slot().FillWidth(1.3f)
            [
                SNew(SBorder).BorderImage(&Section).Padding(FMargin(20.f, 15.f))[StageLists]
            ]
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
        [
            Body(TAttribute<FText>::CreateLambda([this] { return GetCampaignNotice(); }), 16, FSlateColor(Gold))
        ];

    return SAssignNew(CampaignScreen, SWidgetSwitcher)
        + SWidgetSwitcher::Slot()
        [
            Page(RegimentUiText::ForLanguage(LOCTEXT("CampaignTitle", "Кампании"), LOCTEXT("CampaignTitleEnglish", "Campaigns")),
                RegimentUiText::ForLanguage(
                    LOCTEXT("CampaignRule", "Победа открывает следующую битву. Пройденные этапы можно повторить."),
                    LOCTEXT("CampaignRuleEnglish", "Win to unlock the next battle. You can replay completed stages.")),
                Content, FOnClicked::CreateSP(this, &SRegimentMissionHud::BackToMainMenu), FSlateColor(Gold))
        ]
        + SWidgetSwitcher::Slot()[MakeCampaignBriefing()];
}

FReply SRegimentMissionHud::PreviewCampaignStage(int32 Campaign, int32 Mission)
{
    const auto& Routes = RegimentHistoricalCampaign::Catalog();
    if (!Routes.IsValidIndex(Campaign) || !Routes[Campaign].Stages.IsValidIndex(Mission) ||
        !OnCampaignUnlocked || !OnCampaignUnlocked(Campaign, Mission))
        return FReply::Handled();
    FMissionPreset Preview;
    if (!RegimentMissionPresets::LoadBuiltIn(Routes[Campaign].Stages[Mission].MissionId, Preview))
    {
        CampaignNotice = LOCTEXT("CampaignBriefingUnavailable", "Не удалось открыть брифинг миссии.");
        return FReply::Handled();
    }
    CampaignNotice = FText::GetEmpty();
    CampaignIndex = Campaign;
    CampaignMission = Mission;
    FText Error;
    CampaignBriefingMap = BuildMissionAuthoringPreview(Preview, Error);
    CampaignBriefingArt->SetContent(MissionHudSlate::MakeBriefingArt(CampaignBriefingMap,
        Preview.HistoricalIdentity.IsValid(), true));
    CampaignBriefingHistory = MissionHudSlate::BuildBriefingHistory(Preview);
    CampaignPreview = MoveTemp(Preview);
    FillBriefingSources(CampaignSources, CampaignPreview->Sources);
    if (CampaignSourcesArea)
        CampaignSourcesArea->SetExpanded(false);
    if (CampaignBriefingScroll)
        CampaignBriefingScroll->ScrollToStart();
    CampaignScreen->SetActiveWidgetIndex(1);
    if (CampaignLaunchButton)
        return FReply::Handled().SetUserFocus(CampaignLaunchButton.ToSharedRef(), EFocusCause::SetDirectly);
    return FReply::Handled();
}

FReply SRegimentMissionHud::LaunchCampaignStage()
{
    if (CampaignPreview && OnStartCampaign && OnCampaignUnlocked && OnCampaignUnlocked(CampaignIndex, CampaignMission))
        OnStartCampaign(CampaignIndex, CampaignMission);
    return FReply::Handled();
}

TSharedRef<SWidget> SRegimentMissionHud::MakeCampaignBriefing()
{
    using namespace MainMenuSlate;
    return SNew(SBox).WidthOverride(1200.f).HeightOverride(692.f)
    [
        SNew(SBorder).BorderImage(&Shell).Padding(FMargin(28, 22))
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
            [
                Heading(TAttribute<FText>::CreateLambda([this]
                    { return CampaignPreview ? FText::FromString(CampaignPreview->Name) : FText::GetEmpty(); }), 34.f)
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 14)
            [Rule()]
            + SVerticalBox::Slot().FillHeight(1.f)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1.16f).Padding(0, 0, 18, 0)
                [
                    SAssignNew(CampaignBriefingScroll, SScrollBox)
                    + SScrollBox::Slot().Padding(0, 0, 0, 10)
                    [
                        SNew(SBorder).BorderImage(&CampaignPlate).Padding(FMargin(14, 11))
                        [Readout(TAttribute<FText>::CreateLambda([this]
                            { return CampaignPreview ? MissionInstruction(*CampaignPreview) : FText::GetEmpty(); }))]
                    ]
                    + SScrollBox::Slot().Padding(0, 0, 0, 8)
                    [Readout(TAttribute<FText>::CreateLambda([this]
                        { return CampaignPreview ? PlayerBriefing(*CampaignPreview) : FText::GetEmpty(); }))]
                    + SScrollBox::Slot().Padding(0, 4, 10, 12)
                    [MakeBriefingHistory(TAttribute<FText>::CreateLambda([this] { return CampaignBriefingHistory; }))]
                    + SScrollBox::Slot().Padding(0, 0, 10, 12)
                    [
                        SNew(SBox)
                        .Visibility_Lambda([this]
                        {
                            return CampaignPreview && !CampaignPreview->StartsInBattle()
                                ? EVisibility::Visible : EVisibility::Collapsed;
                        })
                        [Readout(TAttribute<FText>::CreateLambda([this]
                            { return CampaignPreview ? OpeningBriefing(*CampaignPreview) : FText::GetEmpty(); }))]
                    ]
                    + SScrollBox::Slot()[MakeBriefingSources(CampaignSourcesArea, CampaignSources)]
                ]
                + SHorizontalBox::Slot().FillWidth(.84f).VAlign(VAlign_Top)
                [SAssignNew(CampaignBriefingArt, SBox)]
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 8)
            [MakeText(TAttribute<FText>::CreateLambda([this] { return GetCampaignNotice(); }), 15, FSlateColor(Brass))]
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth()
                [
                    Action(LOCTEXT("BackToCampaignStages", "К этапам"), FOnClicked::CreateLambda([this]
                        {
                            RegimentAudioSettings::PlayMenuSound(World, RegimentAudioSettings::EMenuSound::Back);
                            ShowCampaignMenu();
                            return FReply::Handled();
                        }))
                ]
                + SHorizontalBox::Slot().FillWidth(1.f).HAlign(HAlign_Right)
                [
                    SAssignNew(CampaignLaunchButton, SButton)
                    .ButtonStyle(&PrimaryStyle()).ContentPadding(FMargin(23, 11))
                    .OnClicked(FOnClicked::CreateSP(this, &SRegimentMissionHud::LaunchCampaignStage))
                    [MakeText(LOCTEXT("StartCampaignBattle", "Начать бой"), 17, FSlateColor(DarkInk), true)]
                ]
            ]
        ]
    ];
}

TSharedRef<SWidget> SRegimentMissionHud::MakeSetupPanel()
{
    using namespace MainMenuSlate;
    const auto Title = [this]
    {
        return ModuleId.IsEmpty() ? LOCTEXT("PracticeSetup", "Своя битва") : RegimentGameModules::Name(ModuleId);
    };
    const auto TwoTeams = [](const TSharedRef<SWidget>& BlueTable, const TSharedRef<SWidget>& OrangeTable)
    {
        return SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Top).Padding(0, 0, 22, 0)
            [BlueTable]
            + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Top)
            [OrangeTable];
    };
    const auto Scroll = [](const TSharedRef<SWidget>& Content)
    {
        return SNew(SScrollBox) + SScrollBox::Slot().Padding(0, 0, 12, 0)[Content];
    };
    const auto RosterTab = [this](int32 Team, const FText& Label)
    {
        return SNew(SButton).ButtonStyle(&RowStyle()).ContentPadding(FMargin(13, 8))
            .ButtonColorAndOpacity_Lambda([this, Team] { return FSlateColor(ArmyRosterTeam == Team ? Gold : Steel); })
            .OnClicked_Lambda([this, Team]
            {
                ArmyRosterTeam = Team;
                return FReply::Handled();
            })
            [
                MakeText(TAttribute<FText>::CreateLambda([this, Team, Label]
                {
                    int32 Enabled = 0;
                    for (int32 Slot = 0; Slot < MissionMaxRegimentsPerTeam; ++Slot)
                        Enabled += Draft.Roster[MissionRosterIndex(Team, Slot)].bEnabled ? 1 : 0;
                    return FText::Format(LOCTEXT("RosterTabCount", "{0} · {1}/{2}"), Label, Enabled, MissionMaxRegimentsPerTeam);
                }), 16, TAttribute<FSlateColor>::CreateLambda([this, Team]
                {
                    return FSlateColor(ArmyRosterTeam == Team ? DarkInk : Paper);
                }), true)
            ];
    };
    return SNew(SBorder)
        .BorderImage(&Shell)
        .Padding(FMargin(24, 20))
        [
            SNew(SBox).WidthOverride(EditorWidth)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 14)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                    [
                        SNew(STextBlock).Text_Lambda(Title).Font(TitleFont(34.f)).ColorAndOpacity(Gold)
                    ]
                    + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(24, 0, 20, 0)
                    [
                        SNew(STextBlock)
                        .Visibility_Lambda([this, Title]
                        {
                            return SetupStep == ESetupStep::Scenario || Draft.Name == Title().ToString()
                                ? EVisibility::Hidden : EVisibility::Visible;
                        })
                        .Text_Lambda([this] { return FText::FromString(Draft.Name); })
                        .Justification(ETextJustify::Right)
                        .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 17))
                        .ColorAndOpacity(Muted)
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 9, 0)
                    [
                        SNew(SComboButton)
                        .Visibility_Lambda([this]
                        {
                            return ModuleId.IsEmpty() && !Draft.IsReadOnly() && !ScenarioPreview
                                ? EVisibility::Visible : EVisibility::Collapsed;
                        })
                        .ButtonStyle(&RowStyle()).ButtonColorAndOpacity(Steel)
                        .ContentPadding(FMargin(12, 7))
                        .OnGetMenuContent(this, &SRegimentMissionHud::MakeStaffEraMenu)
                        .ButtonContent()
                        [
                            MakeText(TAttribute<FText>::CreateLambda([this]
                            {
                                return FText::Format(LOCTEXT("SelectedStaffEra", "Эпоха · {0}"),
                                    Draft.Era.IsSet() ? RegimentGameModules::Name(Draft.Era.Id)
                                        : LOCTEXT("StaffPracticeTitle", "Полигон без фракций"));
                            }), 15, FSlateColor(Paper), true)
                        ]
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 9, 0)
                    [
                        SNew(SComboButton)
                        .Visibility_Lambda([this]
                        {
                            return Draft.Era.IsSet() ? EVisibility::Visible : EVisibility::Collapsed;
                        })
                        .ButtonStyle(&RowStyle()).ButtonColorAndOpacity(Steel)
                        .ContentPadding(FMargin(12, 7))
                        .OnGetMenuContent(this, &SRegimentMissionHud::MakeEraTroopCatalogue)
                        .ButtonContent()
                        [MakeText(TAttribute<FText>::CreateLambda([this]
                        {
                            return Draft.Era.Id == MagicalMedievalEraId
                                ? LOCTEXT("D20TroopReference", "Справочник войск")
                                : LOCTEXT("EraTroops", "Войска эпохи");
                        }), 15, FSlateColor(Paper), true)]
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                    [
                        Action(TAttribute<FText>::CreateLambda([this]
                        {
                            return ModuleId.IsEmpty() || ModuleId == MagicalMedievalEraId
                                ? RegimentUiText::ForLanguage(
                                    LOCTEXT("BackHome", "Главное меню"),
                                    LOCTEXT("BackHomeEnglish", "Main Menu")) : LOCTEXT("ReturnToModules", "К эпохам");
                        }), FOnClicked::CreateSP(this, &SRegimentMissionHud::ReturnToModules))
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 20)
                [MakeSetupSteps()]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(SBox).HeightOverride_Lambda([this]
                    {
                        return FOptionalSize(SetupStep == ESetupStep::Deployment ? 552.f : 520.f);
                    })
                    [
                        SNew(SWidgetSwitcher)
                        .WidgetIndex_Lambda([this] { return static_cast<int32>(SetupStep); })
                        + SWidgetSwitcher::Slot()
                        [MakeScenarioStep()]
                        + SWidgetSwitcher::Slot()
                        [Scroll(MakeBattlefieldStep())]
                        + SWidgetSwitcher::Slot()
                        [
                            Scroll(SNew(SVerticalBox)
                                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16)
                                [
                                    SNew(SBox)
                                    .Visibility_Lambda([this] { return Draft.Era.IsSet() ? EVisibility::Visible : EVisibility::Collapsed; })
                                    [MakeFactionTab()]
                                ]
                                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 14)
                                [
                                    SNew(SBox)
                                    .Visibility_Lambda([this]
                                    {
                                        return Draft.Era.Id == MagicalMedievalEraId ? EVisibility::Visible : EVisibility::Collapsed;
                                    })
                                    [TwoTeams(MakeIndividualRoster(0, false), MakeIndividualRoster(1, false))]
                                ]
                                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 14)
                                [
                                    TwoTeams(
                                        MakeStaffCommanderPanel(Draft, 0,
                                            FSimpleDelegate::CreateSP(this, &SRegimentMissionHud::ClearPresetNotice)),
                                        MakeStaffCommanderPanel(Draft, 1,
                                            FSimpleDelegate::CreateSP(this, &SRegimentMissionHud::ClearPresetNotice)))
                                ]
                                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
                                [
                                    SNew(SHorizontalBox)
                                    + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0)
                                    [RosterTab(0, LOCTEXT("BlueRosterTab", "Полки синих"))]
                                    + SHorizontalBox::Slot().AutoWidth()
                                    [RosterTab(1, LOCTEXT("OrangeRosterTab", "Полки оранжевых"))]
                                ]
                                + SVerticalBox::Slot().AutoHeight()
                                [
                                    SNew(SWidgetSwitcher).WidgetIndex_Lambda([this] { return ArmyRosterTeam; })
                                    + SWidgetSwitcher::Slot()[MakeRosterTable(0)]
                                    + SWidgetSwitcher::Slot()[MakeRosterTable(MissionRegimentsPerTeam)]
                                ]
                                + SVerticalBox::Slot().AutoHeight().Padding(0, 9, 0, 0)
                                [
                                    MakeText(TAttribute<FText>::CreateLambda([this]
                                    {
                                        return Draft.FigureTarget > 0
                                            ? FText::Format(LOCTEXT("ScaledRoster", "Таблица задаёт пропорции. В бою {0} фигур с командным составом."),
                                                FText::AsNumber(Draft.FigureTarget))
                                            : LOCTEXT("FixedStaff", "До 100 фигур в полку с командованием.");
                                    }), 14, FSlateColor(Muted))
                                ])
                        ]
                        + SWidgetSwitcher::Slot()
                        [
                            Scroll(SNew(SVerticalBox)
                                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
                                [MakeDeploymentPreview()]
                                + SVerticalBox::Slot().AutoHeight()
                                [
                                    SNew(SExpandableArea)
                                    .InitiallyCollapsed(true)
                                    .HeaderContent()
                                    [Heading(LOCTEXT("AdvancedDeployment", "Координаты и группы"), 24.f)]
                                    .BodyContent()
                                    [
                                        SNew(SVerticalBox)
                                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 9)
                                        [
                                            Body(LOCTEXT("DeploymentHint",
                                                "X идёт между сторонами, Y — вдоль фронта. «Авто» возвращает стандартную точку полка."), 14)
                                        ]
                                        + SVerticalBox::Slot().AutoHeight()
                                        [TwoTeams(MakeIndividualRoster(0, true), MakeIndividualRoster(1, true))]
                                        + SVerticalBox::Slot().AutoHeight()
                                        [TwoTeams(MakeDeploymentTable(0), MakeDeploymentTable(MissionRegimentsPerTeam))]
                                    ]
                                ])
                        ]
                        + SWidgetSwitcher::Slot()
                        [Scroll(MakeLaunchStep())]
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 16, 0, 0)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 14, 0)
                    [
                        SNew(SBox).Visibility_Lambda([this]
                        {
                            return SetupStep == ESetupStep::Scenario ? EVisibility::Collapsed : EVisibility::Visible;
                        })
                        [
                            MakeControl(LOCTEXT("PriorStep", "Назад"), LOCTEXT("PriorStepHelp", "К предыдущему шагу"),
                                112.f, 46.f, FSlateColor(ControlTint),
                                FOnClicked::CreateLambda([this]
                                {
                                    if (SetupStep != ESetupStep::Scenario)
                                        SetSetupStep(static_cast<ESetupStep>(static_cast<int32>(SetupStep) - 1));
                                    return FReply::Handled();
                                }), true)
                        ]
                    ]
                    + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(0, 0, 18, 0)
                    [
                        SNew(STextBlock)
                        .Text_Lambda([this] { return SetupStatus(); })
                        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
                        .ColorAndOpacity_Lambda([this] { return FSlateColor(bPresetError ? Orange : Muted); })
                        .AutoWrapText(true)
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 18, 0)
                    [
                        SNew(SHorizontalBox)
                        .Visibility_Lambda([this]
                        {
                            return SetupStep == ESetupStep::Scenario && PreviewedPreset().IsReadOnly()
                                ? EVisibility::Visible : EVisibility::Collapsed;
                        })
                        + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
                        [
                            SNew(SBox).WidthOverride(215.f).HeightOverride(PresetControlHeight)
                            [
                                SAssignNew(BriefingCopyName, SEditableTextBox)
                                .Style(&MissionHudSlate::PresetNameStyle())
                                .Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
                                .Padding(FMargin(10, 3))
                                .HintText(LOCTEXT("OptionalCopyName", "Название копии"))
                            ]
                        ]
                        + SHorizontalBox::Slot().AutoWidth()
                        [
                            MissionHudSlate::MakeControl(LOCTEXT("CreateBriefingCopy", "Создать копию"),
                                LOCTEXT("CreateBriefingCopyHelp", "Сохранить копию и открыть редактор"),
                                188.f, PresetControlHeight, FSlateColor(MissionHudSlate::ControlTint),
                                FOnClicked::CreateSP(this, &SRegimentMissionHud::SavePresetCopy, true), true)
                        ]
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 14, 0)
                    [MakePresetControls()]
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        SNew(SBox).WidthOverride(245.f).HeightOverride(46.f)
                        [
                            SNew(SButton)
                            .ButtonStyle(&PrimaryStyle())
                            .HAlign(HAlign_Center)
                            .VAlign(VAlign_Center)
                            .OnClicked(FOnClicked::CreateSP(this, &SRegimentMissionHud::AdvanceSetup))
                            [
                                MakeText(TAttribute<FText>::CreateLambda([this] { return NextStepLabel(); }),
                                    17, FSlateColor(FLinearColor(FColor::FromHex(TEXT("231A10")))), true)
                            ]
                        ]
                    ]
                ]
            ]
        ];
}

TSharedRef<SWidget> SRegimentMissionHud::MakeIndividualRosterMenu(int32 Team, int32 Slot)
{
    FMenuBuilder Menu(true, nullptr);
    const auto* Era = RegimentEraCatalog::Find(Draft.Era.Id);
    const auto* Faction = Era ? RegimentEraCatalog::FindFaction(*Era,
        Team == 0 ? Draft.Era.BlueFaction : Draft.Era.OrangeFaction) : nullptr;
    if (Faction)
        for (const auto& Profile : MissionIndividualProfiles())
        {
            if (!MissionCanRecruit(*Faction, Profile))
                continue;
            Menu.AddMenuEntry(Profile.Name, FText::GetEmpty(), FSlateIcon(),
                FUIAction(FExecuteAction::CreateLambda([this, Team, Slot, Kind = Profile.Kind]
                {
                    if (Draft.IsReadOnly())
                        return;
                    Draft.Individuals[Team][Slot] = FMissionIndividual{Kind};
                    ClearPresetNotice();
                })));
        }
    return Menu.MakeWidget();
}

TSharedRef<SWidget> SRegimentMissionHud::MakeIndividualRoster(int32 Team, bool bDeployment)
{
    using namespace MissionHudSlate;
    const auto Rows = SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(12, 0, 12, 7)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
            [
                MakeText(Team == 0 ? LOCTEXT("BlueIndividuals", "Персонажи синих") :
                    LOCTEXT("OrangeIndividuals", "Персонажи оранжевых"), 19, FSlateColor(Team == 0 ? Blue : Orange), true)
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
            [
                SNew(SBox).Visibility(bDeployment ? EVisibility::Collapsed : EVisibility::Visible)
                [
                    MakeText(TAttribute<FText>::CreateLambda([this, Team]
                    {
                        return FText::Format(LOCTEXT("IndividualEquipmentSubtotal", "Снаряжение · {0} монет"),
                            FText::AsNumber(MissionIndividualEquipmentCost(Draft, Team)));
                    }), 15, FSlateColor(Brass))
                ]
            ]
        ];
    auto Selected = [this, Team](int32 Slot) { return Draft.Individuals[Team][Slot].Kind != EMissionIndividualKind::None; };
    for (int32 Slot = 0; Slot < MissionIndividualSlots; ++Slot)
    {
        if (bDeployment)
        {
            Rows->AddSlot().AutoHeight().Padding(0, 0, 0, 4)
            [MakeIndividualDeploymentRow(Team, Slot)];
            continue;
        }
        Rows->AddSlot().AutoHeight().Padding(0, 0, 0, 4)
        [
            SNew(SBorder).BorderImage(&RosterRow).Padding(FMargin(12, 4))
            .Visibility_Lambda([Selected, Slot]
            {
                if (Selected(Slot))
                    return EVisibility::Visible;
                for (int32 Earlier = 0; Earlier < Slot; ++Earlier)
                    if (!Selected(Earlier))
                        return EVisibility::Collapsed;
                return EVisibility::Visible;
            })
            [
                SNew(SOverlay)
                + SOverlay::Slot().HAlign(HAlign_Left)
                [
                    SNew(SComboButton)
                    .Visibility_Lambda([Selected, Slot] { return Selected(Slot) ? EVisibility::Collapsed : EVisibility::Visible; })
                    .ButtonStyle(&ControlStyle()).ButtonColorAndOpacity(ControlTint)
                    .ContentPadding(FMargin(10, 4))
                    .OnGetMenuContent(this, &SRegimentMissionHud::MakeIndividualRosterMenu, Team, Slot)
                    .ButtonContent()[MakeText(LOCTEXT("RecruitIndividual", "Добавить героя, монстра или мага"), 15, FSlateColor(Ink), true)]
                ]
                + SOverlay::Slot()
                [
                    SNew(SHorizontalBox)
                    .Visibility_Lambda([Selected, Slot] { return Selected(Slot) ? EVisibility::Visible : EVisibility::Collapsed; })
                    + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(0, 0, 10, 0)
                    [
                        MakeText(TAttribute<FText>::CreateLambda([this, Team, Slot]
                        {
                            const auto* Profile = MissionIndividualProfile(Draft.Individuals[Team][Slot].Kind);
                            return Profile ? Profile->Name : FText::GetEmpty();
                        }), 16, FSlateColor(Ink), true)
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 14, 0)
                    [
                        SNew(SCheckBox)
                        .Visibility_Lambda([this, Team, Slot]
                        {
                            const auto* Profile = MissionIndividualProfile(Draft.Individuals[Team][Slot].Kind);
                            return Profile && Profile->School != battle::MagicSchool::None
                                ? EVisibility::Visible : EVisibility::Collapsed;
                        })
                        .IsChecked_Lambda([this, Team, Slot]
                        {
                            return Draft.Individuals[Team][Slot].bMedallion ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
                        })
                        .OnCheckStateChanged_Lambda([this, Team, Slot](ECheckBoxState State)
                        {
                            Draft.Individuals[Team][Slot].bMedallion = State == ECheckBoxState::Checked;
                            ClearPresetNotice();
                        })
                        .ToolTipText(LOCTEXT("IndividualMedallionHelp", "Один медальон на мага. Заклинания стоят на 1 ману меньше, минимум 1."))
                        [MakeText(FText::Format(LOCTEXT("IndividualMedallion", "Медальон упрощения · {0} монет"),
                            FText::AsNumber(SimplificationMedallionPrice)), 14, FSlateColor(Brass))]
                    ]
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        MakeControl(LOCTEXT("RemoveIndividual", "Убрать"), LOCTEXT("RemoveIndividualHelp", "Убрать персонажа из армии"),
                            91.f, PresetControlHeight, FSlateColor(ControlTint),
                            FOnClicked::CreateLambda([this, Team, Slot]
                            {
                                Draft.Individuals[Team][Slot] = {};
                                ClearPresetNotice();
                                return FReply::Handled();
                            }), true)
                    ]
                ]
            ]
        ];
    }

    return SNew(SBorder).BorderImage(&MainMenuSlate::Section).Padding(FMargin(0, 8, 0, 5))
        .IsEnabled_Lambda([this] { return !Draft.IsReadOnly(); })
        .Visibility_Lambda([this, Team, bDeployment]
        {
            return Draft.Era.Id == MagicalMedievalEraId && (!bDeployment || MissionIndividualCount(Draft, Team) > 0)
                ? EVisibility::Visible : EVisibility::Collapsed;
        })[Rows];
}

TSharedRef<SWidget> SRegimentMissionHud::MakeIndividualDeploymentRow(int32 Team, int32 Slot)
{
    using namespace MissionHudSlate;
    const auto Coordinate = [this, Team, Slot](bool bX)
    {
        const auto Limit = [this, bX] { return (bX ? Draft.Field.HalfWidth() : Draft.Field.HalfHeight()) - MissionStartInset; };
        return MakeField<float>(CoordinateWidth,
            TAttribute<TOptional<float>>::CreateLambda([Limit]() -> TOptional<float> { return -Limit(); }),
            TAttribute<TOptional<float>>::CreateLambda([Limit]() -> TOptional<float> { return Limit(); }),
            bX ? LOCTEXT("IndividualStartX", "Старт X, м") : LOCTEXT("IndividualStartY", "Старт Y, м"),
            TAttribute<float>::CreateLambda([this, Team, Slot, bX]
            {
                const auto Position = MissionIndividualPose(Draft, Team, Slot).position;
                return bX ? Position.x : Position.y;
            }),
            SSpinBox<float>::FOnValueChanged::CreateLambda([this, Team, Slot, bX](float Value)
            {
                auto& Entry = Draft.Individuals[Team][Slot];
                (bX ? Entry.StartX : Entry.StartY) = Value;
                ClearPresetNotice();
            }));
    };
    return SNew(SBorder).BorderImage(&RosterRow).Padding(FMargin(12, 4))
        .Visibility_Lambda([this, Team, Slot]
        {
            return Draft.Individuals[Team][Slot].Kind == EMissionIndividualKind::None ? EVisibility::Collapsed : EVisibility::Visible;
        })
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(0, 0, ColumnGap, 0)
            [
                MakeText(TAttribute<FText>::CreateLambda([this, Team, Slot]
                {
                    const auto* Profile = MissionIndividualProfile(Draft.Individuals[Team][Slot].Kind);
                    return Profile ? FText::Format(LOCTEXT("IndividualMapLabel", "П{0} · {1}"),
                        FText::AsNumber(Slot + 1), Profile->Name) : FText::GetEmpty();
                }), 15, FSlateColor(Ink), true)
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, ColumnGap, 0)[Coordinate(true)]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, ColumnGap, 0)[Coordinate(false)]
            + SHorizontalBox::Slot().AutoWidth()
            [
                SNew(SBox).IsEnabled_Lambda([this, Team, Slot]
                {
                    const auto& Entry = Draft.Individuals[Team][Slot];
                    return Entry.StartX.has_value() || Entry.StartY.has_value();
                })
                [
                    MakeControl(LOCTEXT("AutoStart", "Авто"), LOCTEXT("IndividualAutoStart", "Вернуть стандартную точку персонажа"),
                        AutoPositionWidth, PresetControlHeight, FSlateColor(ControlTint),
                        FOnClicked::CreateLambda([this, Team, Slot]
                        {
                            auto& Entry = Draft.Individuals[Team][Slot];
                            Entry.StartX.reset();
                            Entry.StartY.reset();
                            ClearPresetNotice();
                            return FReply::Handled();
                        }), true)
                ]
            ]
        ];
}

const FRegimentEraFaction* SRegimentMissionHud::RosterFaction(int32 Index) const
{
    const auto* Era = RegimentEraCatalog::Find(Draft.Era.Id);
    if (!Era)
        return nullptr;
    const auto* Team = RegimentEraCatalog::FindFaction(*Era,
        FStringView(MissionTeam(Index) == 0 ? Draft.Era.BlueFaction : Draft.Era.OrangeFaction));
    return RegimentEraCatalog::RosterFaction(Era, Team, Draft.Roster[Index]);
}

namespace
{
float PrimaryWeaponRange(const FRegimentEraTroop& Troop)
{
    return Troop.RangedWeapon != battle::RangedWeapon::None || battle::IsSiegeEngine(Troop.Platform)
        ? battle::BaseProjectileRange(Troop.Weapon) : Troop.Weapon.range;
}

FText TroopParameters(const FRegimentEraTroop& Troop)
{
    auto Parameters = FText::Format(LOCTEXT("TroopBaseStats",
        "Здоровье {0}  ·  Броня {1}  ·  Скорость {2} м/с\nУрон {3}  ·  Дальность {4} м  ·  Интервал атак {5} с"),
        FText::AsNumber(Troop.Health), FText::AsNumber(Troop.Armour), FText::AsNumber(Troop.Speed),
        FText::AsNumber(Troop.Weapon.damage), FText::AsNumber(PrimaryWeaponRange(Troop)),
        FText::AsNumber(double(Troop.Weapon.cooldown_ticks) * FRegimentBattlePlayback::StepSeconds));
    if (Troop.Ammunition)
        Parameters = FText::Format(LOCTEXT("TroopAmmoStat", "{0}  ·  Боезапас {1}"), Parameters, Troop.Ammunition);
    if (Troop.SecondaryFirearm)
    {
        const auto& Firearm = *Troop.SecondaryFirearm;
        const FText Name = Firearm.Name.IsEmpty()
            ? LOCTEXT("SecondaryMusket", "Кремнёвый мушкет и штык") : FText::FromString(Firearm.Name);
        Parameters = FText::Format(LOCTEXT("SecondaryFirearmStats",
            "{0}\n{1} · урон {2} · дальность {3} м · интервал выстрелов {4} с · боезапас {5}"),
            Parameters, Name, FText::AsNumber(Firearm.Weapon.damage), FText::AsNumber(battle::BaseProjectileRange(Firearm.Weapon)),
            FText::AsNumber(double(Firearm.Weapon.cooldown_ticks) * FRegimentBattlePlayback::StepSeconds),
            FText::AsNumber(Firearm.Ammunition));
    }
    if (Troop.MountedJavelin)
        Parameters = FText::Format(LOCTEXT("MountedJavelinStats", "{0}\nМетательные дротики {1}  ·  Дальность {2} м"),
            Parameters, Troop.MountedJavelin->Stock, FText::AsNumber(battle::BaseProjectileRange(Troop.MountedJavelin->Weapon)));
    const auto& MountedArchery = Troop.MountedBow ? Troop.MountedBow : Troop.MountedCrossbow;
    if (MountedArchery)
        Parameters = FText::Format(LOCTEXT("MountedArcheryStats", "{0}\n{1}  ·  Боезапас {2}  ·  Дальность {3} м"),
            Parameters, Troop.MountedBow ? LOCTEXT("MountedBowWeapon", "Лук") : LOCTEXT("MountedCrossbowWeapon", "Арбалет"),
            FText::AsNumber(MountedArchery->Stock), FText::AsNumber(battle::BaseProjectileRange(MountedArchery->Weapon)));
    return Parameters;
}

FText DescribeTroop(const FRegimentEraTroop& Troop)
{
    return Troop.Description.IsEmpty() ? TroopParameters(Troop)
        : FText::Format(LOCTEXT("TroopDescriptionAndStats", "{0}\n{1}"), FText::FromString(Troop.Description), TroopParameters(Troop));
}

FText DescribeInfantry(const FRegimentEraInfantryProfile& Infantry)
{
    auto Details = DescribeTroop(Infantry.Troop);
    if (Infantry.Pilum)
        Details = FText::Format(LOCTEXT("PilumStats", "{0}\nПилумы {1}  ·  Дальность {2} м"),
            Details, Infantry.Pilum->Ammunition, FText::AsNumber(battle::BaseProjectileRange(Infantry.Pilum->Weapon)));
    if (Infantry.bLooseOrder)
        Details = FText::Format(LOCTEXT("LooseOrderStats", "{0}\nРассыпной строй"), Details);
    return Details;
}
}

TSharedRef<SWidget> SRegimentMissionHud::MakeEraTroopCatalogue()
{
    using namespace MainMenuSlate;
    const auto* Era = RegimentEraCatalog::Find(Draft.Era.Id);
    if (!Era)
        return SNullWidget::NullWidget;
    if (Era->Id == TEXT("magical_medieval"))
        return MakeD20TroopCatalogue(*Era);
    auto List = SNew(SScrollBox);
    for (const auto& Faction : Era->Factions)
    {
        auto Cards = SNew(SVerticalBox);
        TSet<FString> Names;
        const auto AddTroop = [&Cards, &Names](const FRegimentEraTroop& Troop, FText Details = FText::GetEmpty())
        {
            if (!Troop.Name.IsEmpty() && !Names.Contains(Troop.Name))
            {
                Names.Add(Troop.Name);
                Cards->AddSlot().AutoHeight().Padding(12, 8)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 3)
                    [MakeText(FText::FromString(Troop.Name), 16, FSlateColor(Paper), true)]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock).Text(Details.IsEmpty() ? DescribeTroop(Troop) : MoveTemp(Details))
                        .AutoWrapText(true).ColorAndOpacity(Muted)
                    ]
                ];
            }
        };
        TArray<FString> InfantryIds;
        Faction.InfantryProfiles.GetKeys(InfantryIds);
        InfantryIds.Sort();
        for (const auto& Id : InfantryIds)
        {
            const auto& Infantry = Faction.InfantryProfiles.FindChecked(Id);
            AddTroop(Infantry.Troop, DescribeInfantry(Infantry));
        }
        for (const auto& Troop : Faction.Troops)
            AddTroop(Troop);
        const auto AddVariants = [&AddTroop](const auto& Variants)
        {
            for (const auto& Troop : Variants)
                if (Troop && Troop->Platform == battle::BattlePlatform::FieldGun)
                {
                    AddTroop(RegimentEraCatalog::FieldGunProfile(*Troop, battle::FieldGunClass::Light));
                    AddTroop(RegimentEraCatalog::FieldGunProfile(*Troop, battle::FieldGunClass::Heavy));
                }
                else if (Troop)
                    AddTroop(Troop.GetValue());
        };
        AddVariants(Faction.MountVariants);
        AddVariants(Faction.RangedVariants);
        AddVariants(Faction.Platforms);

        List->AddSlot().Padding(0, 0, 8, 6)
        [
            SNew(SExpandableArea)
            .InitiallyCollapsed(Faction.Id != Draft.Era.BlueFaction)
            .HeaderContent()
            [MakeText(FText::FromString(Faction.Name), 17, FSlateColor(Gold), true)]
            .BodyContent()
            [Cards]
        ];
    }
    return SNew(SBorder).BorderImage(&Shell).Padding(14)
        [SNew(SBox).WidthOverride(540.f).HeightOverride(440.f)[List]];
}

TSharedRef<SWidget> SRegimentMissionHud::MakeD20TroopCatalogue(const FRegimentEraDefinition& Era)
{
    using namespace MainMenuSlate;
    const auto Row = [](FText Name, FText Attack, FText Defense, FText Health, FText Range, bool bHeader)
    {
        const auto Color = FSlateColor(bHeader ? Gold : Paper);
        const auto Number = [Color, bHeader](FText Text, float Width)
        {
            return SNew(SBox).WidthOverride(Width)[MakeText(Text, 14, Color, bHeader)];
        };
        return SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 8, 0)
            [
                SNew(STextBlock).Text(Name).AutoWrapText(true).ColorAndOpacity(Color)
                .Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
            ]
            + SHorizontalBox::Slot().AutoWidth()[Number(Attack, 79.f)]
            + SHorizontalBox::Slot().AutoWidth()[Number(Defense, 78.f)]
            + SHorizontalBox::Slot().AutoWidth()[Number(Health, 65.f)]
            + SHorizontalBox::Slot().AutoWidth()[Number(Range, 91.f)];
    };
    auto List = SNew(SScrollBox);
    for (const auto& Faction : Era.Factions)
    {
        auto Rows = SNew(SVerticalBox);
        Rows->AddSlot().AutoHeight().Padding(10, 4)
        [
            Row(LOCTEXT("D20Unit", "Подразделение"), LOCTEXT("D20Attack", "Атака D20"),
                LOCTEXT("D20Defense", "Защита"), LOCTEXT("D20Health", "Здоровье"),
                LOCTEXT("D20Range", "Дальность, м"), true)
        ];
        TSet<FString> Names;
        const auto Add = [&Rows, &Names, &Row](const FRegimentEraTroop& Troop)
        {
            if (!Troop.D20 || Troop.Name.IsEmpty() || Names.Contains(Troop.Name))
                return;
            Names.Add(Troop.Name);
            const auto Attack = FText::AsNumber(Troop.D20->attack_bonus);
            Rows->AddSlot().AutoHeight().Padding(10, 4)
            [
                Row(FText::FromString(Troop.Name), Troop.D20->attack_bonus >= 0
                    ? FText::Format(LOCTEXT("D20PositiveAttack", "+{0}"), Attack) : Attack,
                    FText::AsNumber(Troop.D20->defense), FText::AsNumber(Troop.Health),
                    FText::AsNumber(Troop.MountedBow ? battle::BaseProjectileRange(Troop.MountedBow->Weapon) :
                        Troop.MountedCrossbow ? battle::BaseProjectileRange(Troop.MountedCrossbow->Weapon) :
                        PrimaryWeaponRange(Troop)), false)
            ];
            if (!Troop.Description.IsEmpty())
                Rows->AddSlot().AutoHeight().Padding(10, 0, 10, 5)
                [
                    SNew(STextBlock).Text(FText::FromString(Troop.Description))
                    .AutoWrapText(true).ColorAndOpacity(Muted).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                ];
        };
        TArray<FString> InfantryIds;
        Faction.InfantryProfiles.GetKeys(InfantryIds);
        InfantryIds.Sort();
        for (const auto& Id : InfantryIds)
            Add(Faction.InfantryProfiles.FindChecked(Id).Troop);
        for (const auto& Troop : Faction.Troops)
            Add(Troop);
        for (const auto& Troop : Faction.RangedVariants)
            if (Troop) Add(Troop.GetValue());
        TArray<FString> MountedIds;
        Faction.MountedProfiles.GetKeys(MountedIds);
        MountedIds.Sort();
        for (const auto& Id : MountedIds)
            Add(Faction.MountedProfiles.FindChecked(Id));
        for (const auto& Troop : Faction.MountVariants)
            if (Troop) Add(Troop.GetValue());
        for (const auto& Troop : Faction.Platforms)
            if (Troop) Add(Troop.GetValue());
        List->AddSlot().Padding(0, 0, 8, 7)
        [
            SNew(SExpandableArea).InitiallyCollapsed(Faction.Id != Draft.Era.BlueFaction)
            .HeaderContent()[MakeText(FText::FromString(Faction.Name), 17, FSlateColor(Gold), true)]
            .BodyContent()[Rows]
        ];
    }
    return SNew(SBorder).BorderImage(&Shell).Padding(14)
    [
        SNew(SBox).WidthOverride(660.f).HeightOverride(486.f)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
            [MakeText(LOCTEXT("D20TroopReference", "Справочник войск"), 20, FSlateColor(Gold), true)]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
            [
                SNew(STextBlock).Text(LOCTEXT("D20Rule", "Попадание: бросок D20 + бонус атаки ≥ защиты цели."))
                .AutoWrapText(true).ColorAndOpacity(Muted)
            ]
            + SVerticalBox::Slot().FillHeight(1.f)[List]
        ]
    ];
}

void SRegimentMissionHud::ChooseInfantryProfile(int32 Index, FString Id)
{
    auto& Row = Draft.Roster[Index];
    const auto* Faction = RosterFaction(Index);
    if (Draft.IsReadOnly() || !Row.bEnabled || Row.bCavalry || Row.Platform != battle::BattlePlatform::None ||
        (!Id.IsEmpty() && (!Faction || !Faction->InfantryProfiles.Contains(Id))))
        return;
    Row.InfantryProfile = MoveTemp(Id);
    Row.RangedClass = ERegimentRangedClass::FactionDefault;
    if (Row.IsSoloFigure())
    {
        Row.FormationFiles = 0;
        Row = Row.Clamped();
    }
    ClearPresetNotice();
}

void SRegimentMissionHud::ChoosePlatform(int32 Index, battle::BattlePlatform Platform, battle::FieldGunClass GunClass)
{
    auto& Row = Draft.Roster[Index];
    const auto* Faction = RosterFaction(Index);
    if (Draft.IsReadOnly() || !Row.bEnabled || !Faction || !RegimentEraCatalog::PlatformTroop(*Faction, Platform))
        return;
    Row.Platform = Platform;
    Row.FieldGunClass = GunClass;
    Row.FormationFiles = 0;
    Row.bStartInWedge = false;
    Row = Row.Clamped();
    if (MissionHudSlate::IsOrcSiegeBeast(Platform, Faction))
        Row.PlatformCount = 1;
    ClearPresetNotice();
}

TSharedRef<SWidget> SRegimentMissionHud::MakeRosterProfileMenu(int32 Index)
{
    FMenuBuilder Menu(true, nullptr);
    const auto* Faction = RosterFaction(Index);
    if (!Faction)
        return Menu.MakeWidget();
    auto& Row = Draft.Roster[Index];
    const auto AddMountClass = [this, &Menu, &Row](ERegimentMountClass Choice, const FRegimentEraTroop* Profile)
    {
        if (!Profile)
            return;
        const bool bDefault = uint8(Choice) == 0;
        const FText Name = bDefault ? FText::Format(LOCTEXT("DefaultTroopProfile", "По фракции · {0}"),
            FText::FromString(Profile->Name)) : FText::FromString(Profile->Name);
        Menu.AddMenuEntry(Name, DescribeTroop(*Profile), FSlateIcon(),
            FUIAction(FExecuteAction::CreateLambda([this, &Row, Choice]
            {
                Row.MountedProfile.Reset();
                Row.MountedClass = Choice;
                ClearPresetNotice();
            }), FCanExecuteAction(), FIsActionChecked::CreateLambda([&Row, Choice]
            {
                return Row.MountedProfile.IsEmpty() && Row.MountedClass == Choice;
            })),
            NAME_None, EUserInterfaceActionType::RadioButton);
    };
    if (Row.Platform != battle::BattlePlatform::None)
    {
        for (bool bMounted : {false, true})
        {
            Menu.AddMenuEntry(bMounted ? LOCTEXT("OrdinaryCavalry", "Конный полк") : LOCTEXT("OrdinaryInfantry", "Пеший полк"),
                FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([this, &Row, bMounted]
                {
                    MissionHudSlate::ResetPlatformRow(Row, bMounted);
                    ClearPresetNotice();
                })));
        }
    }
    else if (Row.bCavalry)
    {
        Menu.BeginSection(TEXT("MountedProfiles"), LOCTEXT("MountedProfiles", "Тип конного полка"));
        TArray<FString> Profiles;
        Faction->MountedProfiles.GetKeys(Profiles);
        Profiles.Sort();
        for (const auto& Id : Profiles)
        {
            const auto& Profile = Faction->MountedProfiles.FindChecked(Id);
            Menu.AddMenuEntry(FText::FromString(Profile.Name), DescribeTroop(Profile), FSlateIcon(),
                FUIAction(FExecuteAction::CreateLambda([this, &Row, Id]
                {
                    Row.MountedProfile = Id;
                    Row.MountedClass = ERegimentMountClass::FactionDefault;
                    ClearPresetNotice();
                }), FCanExecuteAction(), FIsActionChecked::CreateLambda([&Row, Id] { return Row.MountedProfile == Id; })),
                NAME_None, EUserInterfaceActionType::RadioButton);
        }
        for (uint8 Type = 0; Type != uint8(ERegimentMountClass::Count); ++Type)
        {
            const auto Choice = ERegimentMountClass(Type);
            const auto* Profile = RegimentEraCatalog::MountedTroop(*Faction, Choice);
            if (!Profile)
                continue;
            bool bNamed = false;
            for (const auto& Pair : Faction->MountedProfiles)
                bNamed |= Pair.Value.ArchetypeId == Profile->ArchetypeId;
            if (Type == 0 || !bNamed || (Row.MountedProfile.IsEmpty() && Row.MountedClass == Choice))
                AddMountClass(Choice, Profile);
        }
        Menu.EndSection();
    }
    else
    {
        if (!Faction->InfantryProfiles.IsEmpty())
        {
            Menu.BeginSection(TEXT("InfantryProfiles"), LOCTEXT("InfantryProfiles", "Тип пехотного полка"));
            const auto AddInfantry = [this, &Menu, &Row, Index](const FString& Id, const FText& Name, const FText& Help)
            {
                Menu.AddMenuEntry(Name, Help, FSlateIcon(), FUIAction(
                    FExecuteAction::CreateSP(this, &SRegimentMissionHud::ChooseInfantryProfile, Index, Id),
                    FCanExecuteAction(), FIsActionChecked::CreateLambda([&Row, Id]
                    { return Row.InfantryProfile == Id; })), NAME_None, EUserInterfaceActionType::RadioButton);
            };
            if (Faction->Id != RegimentEraCatalog::BansrotFactionId)
                AddInfantry(FString(), LOCTEXT("MixedInfantry", "Смешанный состав"),
                    Draft.Era.Id == TEXT("napoleonic")
                        ? LOCTEXT("MixedNapoleonicInfantryHelp", "Задайте численность отдельно для каждого типа пехоты в таблице.")
                        : LOCTEXT("MixedInfantryHelp", "Выбирайте число мечников, копейщиков и стрелков отдельно."));
            TArray<FString> Profiles;
            Faction->InfantryProfiles.GetKeys(Profiles);
            Profiles.Sort();
            for (const auto& Id : Profiles)
            {
                const auto& Profile = Faction->InfantryProfiles.FindChecked(Id);
                AddInfantry(Id, FText::FromString(Profile.Troop.Name),
                    DescribeInfantry(Profile));
            }
            Menu.EndSection();
        }
        Menu.BeginSection(TEXT("MixedRangedProfiles"), LOCTEXT("MixedRangedProfiles", "Стрелки смешанного полка"));
        for (uint8 Type = 0; Type != uint8(ERegimentRangedClass::Count); ++Type)
        {
            const auto Choice = ERegimentRangedClass(Type);
            const auto* Profile = RegimentEraCatalog::RangedTroop(*Faction, Choice);
            if (!Profile)
                continue;
            const FText Name = Type == 0 ? FText::Format(LOCTEXT("DefaultRangedProfile", "По фракции · {0}"),
                FText::FromString(Profile->Name)) : FText::FromString(Profile->Name);
            Menu.AddMenuEntry(Name, DescribeTroop(*Profile), FSlateIcon(),
                FUIAction(FExecuteAction::CreateLambda([this, &Row, Choice]
                {
                    Row.InfantryProfile.Reset();
                    Row.RangedClass = Choice;
                    ClearPresetNotice();
                }), FCanExecuteAction(), FIsActionChecked::CreateLambda([&Row, Choice]
                    { return Row.InfantryProfile.IsEmpty() && Row.RangedClass == Choice; })),
                NAME_None, EUserInterfaceActionType::RadioButton);
        }
        Menu.EndSection();
    }

    if (MissionHudSlate::HasPlatformChoices(Faction))
    {
        Menu.BeginSection(TEXT("Platforms"), LOCTEXT("PlatformOptions", "Боевая техника"));
        for (int32 Type = 1; Type < MissionPlatformTypeCount; ++Type)
        {
            const auto Platform = static_cast<battle::BattlePlatform>(Type);
            if (const auto* Profile = RegimentEraCatalog::PlatformTroop(*Faction, Platform))
            {
                const auto AddPlatform = [this, &Menu, &Row, Platform, Index](const FRegimentEraTroop& Variant,
                    battle::FieldGunClass GunClass)
                {
                    Menu.AddMenuEntry(FText::FromString(Variant.Name), DescribeTroop(Variant),
                        FSlateIcon(), FUIAction(FExecuteAction::CreateSP(this, &SRegimentMissionHud::ChoosePlatform, Index, Platform, GunClass),
                        FCanExecuteAction(), FIsActionChecked::CreateLambda([&Row, Platform, GunClass]
                        {
                            return Row.Platform == Platform && Row.FieldGunClass == GunClass;
                        })), NAME_None, EUserInterfaceActionType::RadioButton);
                };
                if (Platform == battle::BattlePlatform::FieldGun)
                {
                    const auto Heavy = RegimentEraCatalog::FieldGunProfile(*Profile, battle::FieldGunClass::Heavy);
                    const auto Light = RegimentEraCatalog::FieldGunProfile(*Profile, battle::FieldGunClass::Light);
                    AddPlatform(Heavy, battle::FieldGunClass::Heavy);
                    if (Heavy.Name != Light.Name)
                        AddPlatform(Light, battle::FieldGunClass::Light);
                }
                else
                    AddPlatform(*Profile, battle::FieldGunClass::Heavy);
            }
        }
        Menu.EndSection();
    }
    return Menu.MakeWidget();
}

TSharedRef<SWidget> SRegimentMissionHud::MakeRosterRow(int32 RegimentIndex)
{
    FMissionRosterEntry& Entry = Draft.Roster[RegimentIndex];
    const FText Number = MissionHudSlate::RegimentNumber(RegimentIndex);
    const FSimpleDelegate OnEdit = FSimpleDelegate::CreateSP(this, &SRegimentMissionHud::ClearPresetNotice);
    const auto SoloPlatform = [this, RegimentIndex, &Entry]
    {
        return MissionHudSlate::IsOrcSiegeBeast(Entry.Platform, RosterFaction(RegimentIndex));
    };
    const auto ProfileName = [this, RegimentIndex, &Entry]
    {
        const auto* Faction = RosterFaction(RegimentIndex);
        if (!Faction)
            return FText::GetEmpty();
        if (const auto* Platform = RegimentEraCatalog::PlatformTroop(*Faction, Entry.Platform))
            return FText::FromString(Entry.Platform == battle::BattlePlatform::FieldGun
                ? RegimentEraCatalog::FieldGunProfile(*Platform, Entry.FieldGunClass).Name : Platform->Name);
        if (const auto* Infantry = Faction->InfantryProfiles.Find(Entry.InfantryProfile))
            return FText::FromString(Infantry->Troop.Name);
        if (Faction->Id == RegimentEraCatalog::BansrotFactionId)
            return FText::FromString(Faction->Troops[int32(ERegimentEraRole::Swords)].Name);
        const int32 InfantryRoles = int32(Entry.Swords > 0) + int32(Entry.Archers > 0) + int32(Entry.Spearmen > 0);
        if (!Entry.bCavalry && InfantryRoles > 1)
            return LOCTEXT("MixedRosterType", "Смешанный полк");
        const auto* Profile = Entry.bCavalry ? RegimentEraCatalog::MountedTroop(*Faction, Entry.MountedClass, Entry.MountedProfile)
            : Entry.Archers > 0 ? RegimentEraCatalog::RangedTroop(*Faction, Entry.RangedClass)
            : &Faction->Troops[int32(Entry.Spearmen > Entry.Swords ? ERegimentEraRole::Spearmen : ERegimentEraRole::Swords)];
        if (Profile)
            return FText::FromString(Profile->Name);
        return MissionHudSlate::HasPlatformChoices(Faction) || !Faction->InfantryProfiles.IsEmpty()
            ? LOCTEXT("ChooseTroopProfile", "Выбрать") : FText::GetEmpty();
    };
    return SNew(SBorder)
        .BorderImage(&MissionHudSlate::RosterRow)
        .Padding(FMargin(12, 4))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, MissionHudSlate::ColumnGap, 0)
            [
                SNew(SBox).WidthOverride(MissionHudSlate::EnabledWidth).HAlign(HAlign_Center)
                [
                    SNew(SCheckBox)
                    .ToolTipText(LOCTEXT("EnableRegimentHelp", "Включить полк в миссию"))
                    .IsChecked_Lambda([&Entry] { return Entry.bEnabled ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
                    .OnCheckStateChanged_Lambda([this, &Entry](ECheckBoxState State)
                    {
                        Entry.bEnabled = State == ECheckBoxState::Checked;
                        ClearPresetNotice();
                    })
                ]
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, MissionHudSlate::ColumnGap, 0)
            [
                SNew(SBox).IsEnabled_Lambda([this, RegimentIndex, &Entry]
                {
                    const auto* Faction = RosterFaction(RegimentIndex);
                    return Entry.bEnabled && (!Faction || Faction->Id != RegimentEraCatalog::BansrotFactionId);
                })
                [
                    MissionHudSlate::MakeControl(TAttribute<FText>::CreateLambda([&Entry, Number]
                    {
                        return FText::Format(LOCTEXT("RegimentWithType", "{0} · {1}"), Number,
                            Entry.Platform != battle::BattlePlatform::None ? LOCTEXT("PlatformType", "Особый")
                            : Entry.bCavalry ? LOCTEXT("CavalryType", "Конный") : LOCTEXT("InfantryType", "Пеший"));
                    }), LOCTEXT("ChangeRegimentType", "Сменить тип полка"), MissionHudSlate::NameWidth, 36.f,
                        TAttribute<FSlateColor>::CreateLambda([&Entry]
                        {
                            return FSlateColor(Entry.bCavalry || Entry.Platform != battle::BattlePlatform::None
                                ? MissionHudSlate::SelectedTint : MissionHudSlate::ControlTint);
                        }),
                        FOnClicked::CreateLambda([this, &Entry]
                        {
                            if (Entry.Platform != battle::BattlePlatform::None)
                                MissionHudSlate::ResetPlatformRow(Entry, false);
                            else
                            {
                                Entry.bCavalry = !Entry.bCavalry;
                                Entry.bStartInWedge = false;
                                Entry.InfantryProfile.Reset();
                                Entry.MountedProfile.Reset();
                                if (Entry.bCavalry && Entry.Mounted == 0)
                                    Entry.Mounted = FMath::Max(1, Entry.Swords + Entry.Archers + Entry.Spearmen);
                                if (!Entry.bCavalry && (Entry.Swords + Entry.Archers + Entry.Spearmen) == 0)
                                {
                                    Entry.Swords = FMath::Min(Entry.Mounted, MissionMaxSwords);
                                    Entry.Spearmen = Entry.Mounted - Entry.Swords;
                                }
                            }
                            ClearPresetNotice();
                            return FReply::Handled();
                        }), true)
                ]
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, MissionHudSlate::ColumnGap, 0)
            [
                SNew(SWidgetSwitcher)
                .WidgetIndex_Lambda([&Entry] { return Entry.Platform == battle::BattlePlatform::None ? 0 : 1; })
                + SWidgetSwitcher::Slot()
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                    [
                        SNew(STextBlock)
                        .Text(LOCTEXT("NamedRegimentCount", "Солдат"))
                        .ColorAndOpacity(MissionHudSlate::Muted)
                        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 11))
                        .Visibility_Lambda([&Entry]
                        {
                            return !Entry.bCavalry && !Entry.InfantryProfile.IsEmpty()
                                ? EVisibility::Visible : EVisibility::Collapsed;
                        })
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        MissionHudSlate::MakeNumberInput(Entry, &FMissionRosterEntry::Swords, MissionMaxSwords,
                            TAttribute<FText>::CreateLambda([this, RegimentIndex]
                            {
                                const auto* Faction = RosterFaction(RegimentIndex);
                                const auto Name = Faction ? FText::FromString(Faction->Troops[int32(ERegimentEraRole::Swords)].Name)
                                    : LOCTEXT("LegacySwords", "Мечники");
                                return FText::Format(LOCTEXT("TroopRange", "{0} · число солдат от 0 до {1}"), Name, MissionMaxSwords);
                            }), OnEdit)
                    ]
                ]
                + SWidgetSwitcher::Slot()
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                    [
                        SNew(STextBlock)
                        .Text(LOCTEXT("PlatformRosterCount", "Единиц"))
                        .ColorAndOpacity(MissionHudSlate::Muted)
                        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 11))
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        MissionHudSlate::MakeNumberInput(Entry, &FMissionRosterEntry::PlatformCount, MissionMaxPlatforms,
                            FText::Format(LOCTEXT("PlatformCountRange", "Единицы боевой техники · от 1 до {0}"),
                                MissionMaxPlatforms), OnEdit, TAttribute<bool>::CreateLambda(SoloPlatform))
                    ]
                ]
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, MissionHudSlate::ColumnGap, 0)
            [
                MissionHudSlate::MakeNumberInput(Entry, &FMissionRosterEntry::Archers, MissionMaxArchers,
                    LOCTEXT("ArchersRange", "Число стрелков выбранного типа в полку"), OnEdit)
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, MissionHudSlate::ColumnGap, 0)
            [
                MissionHudSlate::MakeNumberInput(Entry, &FMissionRosterEntry::Spearmen, MissionMaxSpecialists,
                    TAttribute<FText>::CreateLambda([this, RegimentIndex]
                    {
                        const auto* Faction = RosterFaction(RegimentIndex);
                        return Faction ? FText::FromString(Faction->Troops[int32(ERegimentEraRole::Spearmen)].Name)
                            : LOCTEXT("SpearmenRange", "Копейщики с длинным копьём");
                    }), OnEdit)
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, MissionHudSlate::ColumnGap, 0)
            [
                MissionHudSlate::MakeNumberInput(Entry, &FMissionRosterEntry::Mounted, MissionMaxSpecialists,
                    LOCTEXT("MountedRange", "Число всадников в конном полку"), OnEdit)
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, MissionHudSlate::ColumnGap, 0)
            [
                SNew(SBox).WidthOverride(MissionHudSlate::TotalWidth).HAlign(HAlign_Center)
                .ToolTipText(LOCTEXT("TotalCountHelp", "Всего фигур в полку с командным составом."))
                [
                    MissionHudSlate::MakeText(TAttribute<FText>::CreateLambda([&Entry, SoloPlatform]
                    {
                        return Entry.bEnabled ? FText::AsNumber(SoloPlatform() ? 1 : Entry.Total())
                            : LOCTEXT("InactiveTotal", "–");
                    }), 18, FSlateColor(MissionHudSlate::Ink), true)
                ]
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
            [
                SNew(SBox).IsEnabled_Lambda([&Entry] { return Entry.bEnabled; })
                [MissionHudSlate::MakeGroupInput(RegimentIndex, Entry, MissionHudSlate::RosterGroupWidth, OnEdit)]
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(8, 0, 0, 0)
            [
                SNew(SBox).WidthOverride(MissionHudSlate::ProfileWidth)
                .Visibility_Lambda([this] { return Draft.Era.IsSet() ? EVisibility::Visible : EVisibility::Collapsed; })
                [
                    SNew(SComboButton)
                    .ComboButtonStyle(&MissionHudSlate::FactionPickerStyle())
                    .ButtonColorAndOpacity(FSlateColor(MissionHudSlate::ControlTint))
                    .ContentPadding(FMargin(10, 4))
                    .IsEnabled_Lambda([this, RegimentIndex, &Entry]
                    {
                        const auto* Faction = RosterFaction(RegimentIndex);
                        return Entry.bEnabled && Faction;
                    })
                    .ToolTipText_Lambda([this, RegimentIndex, &Entry, ProfileName]
                    {
                        const auto* Faction = RosterFaction(RegimentIndex);
                        const auto* Profile = Faction ? RegimentEraCatalog::PlatformTroop(*Faction, Entry.Platform) : nullptr;
                        if (Profile && !Profile->Description.IsEmpty())
                            return FText::Format(LOCTEXT("PlatformProfileTooltip", "{0}\n{1}"),
                                ProfileName(), FText::FromString(Profile->Description));
                        return ProfileName();
                    })
                    .OnGetMenuContent(this, &SRegimentMissionHud::MakeRosterProfileMenu, RegimentIndex)
                    .ButtonContent()
                    [
                        SNew(STextBlock)
                        .AutoWrapText(true)
                        .Text_Lambda(ProfileName)
                    ]
                ]
            ]
        ];
}

void SRegimentMissionHud::ResetDeploymentPreview()
{
    ++StaffMapDraftRevision;
    if (!DeploymentPreview && DeploymentReport.IsEmpty())
        return;
    DeploymentPreview.Reset();
    DeploymentReport = FText::GetEmpty();
    Invalidate(EInvalidateWidgetReason::Layout);
}

FReply SRegimentMissionHud::RefreshDeploymentPreview()
{
    DeploymentPreview = BuildMissionAuthoringPreview(Draft, DeploymentReport);
    if (DeploymentPreview)
    {
        TArray<FString> Lines;
        for (const auto& Finding : DeploymentPreview->Diagnostics)
            Lines.Add(Finding.Message.ToString());
        DeploymentReport = Lines.IsEmpty() ? LOCTEXT("ClearDeploymentPreview", "Ошибок расстановки не найдено.")
                                           : FText::FromString(FString::Join(Lines, TEXT("\n")));
    }
    if (DeploymentMap)
        DeploymentMap->Invalidate(EInvalidateWidgetReason::Paint);
    Invalidate(EInvalidateWidgetReason::Layout);
    return FReply::Handled();
}

TSharedRef<SWidget> SRegimentMissionHud::MakeDeploymentPreview()
{
    using namespace MainMenuSlate;
    DeploymentMap = MakeStaffMapEditor(Draft, &DeploymentPreview, FSimpleDelegate::CreateLambda([this]
    {
        PresetStatus = FText::GetEmpty();
        bPresetError = false;
        RefreshDeploymentPreview();
    }), &StaffMapDraftRevision);

    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
        [
            SNew(SBox).WidthOverride(1100.f).HeightOverride(458.f)
            [DeploymentMap.ToSharedRef()]
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0, 0, 14, 0)
            [
                Action(LOCTEXT("RefreshStaffMap", "Обновить карту"),
                    FOnClicked::CreateSP(this, &SRegimentMissionHud::RefreshDeploymentPreview))
            ]
            + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
            [
                SNew(SBox).MaxDesiredHeight(75.f)
                [
                    SNew(SScrollBox)
                    + SScrollBox::Slot()
                    [
                        Body(TAttribute<FText>::CreateLambda([this]
                        {
                            if (!DeploymentReport.IsEmpty())
                                return DeploymentReport;
                            return LOCTEXT("DeploymentPreviewStale",
                                "Параметры изменились. Обновите карту, чтобы увидеть расстановку.");
                        }), 14, FSlateColor(Brass))
                    ]
                ]
            ]
        ];
}

TSharedRef<SWidget> SRegimentMissionHud::MakeDeploymentTable(int32 FirstIndex)
{
    using namespace MissionHudSlate;
    const bool bPlayer = FirstIndex == 0;
    const auto Table = SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(12, 0, 12, 10)
        [
            MakeText(bPlayer ? LOCTEXT("BlueDeployment", "Синие полки") : LOCTEXT("OrangeDeployment", "Оранжевые полки"),
                19, FSlateColor(bPlayer ? Blue : Orange), true)
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(12, 0, 12, 7)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, ColumnGap, 0)
            [MakeColumnHeading(LOCTEXT("DeploymentSlot", "Полк"), DeploymentNumberWidth, HAlign_Center)]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, ColumnGap, 0)
            [MakeColumnHeading(LOCTEXT("DeploymentGroup", "Группа"), GroupWidth, HAlign_Center)]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, ColumnGap, 0)
            [MakeColumnHeading(LOCTEXT("DeploymentX", "Старт X, м"), CoordinateWidth, HAlign_Center)]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, ColumnGap, 0)
            [MakeColumnHeading(LOCTEXT("DeploymentY", "Старт Y, м"), CoordinateWidth, HAlign_Center)]
        ];
    for (int32 Slot = 0; Slot < MissionMaxRegimentsPerTeam; ++Slot)
    {
        const int32 Index = MissionRosterIndex(bPlayer ? 0 : 1, Slot);
        Table->AddSlot().AutoHeight().Padding(0, 0, 0, 4.f)
        [MakeDeploymentRow(Index)];
    }
    return Table;
}

TSharedRef<SWidget> SRegimentMissionHud::MakeDeploymentRow(int32 RegimentIndex)
{
    using namespace MissionHudSlate;
    FMissionRosterEntry& Entry = Draft.Roster[RegimentIndex];
    const auto MakeCoordinate = [this, &Entry, RegimentIndex](bool bX)
    {
        const auto Limit = [this, bX]
            {
            return (bX ? Draft.Field.HalfWidth() : Draft.Field.HalfHeight()) - MissionStartInset;
        };
        return MakeField<float>(CoordinateWidth,
            TAttribute<TOptional<float>>::CreateLambda([Limit]() -> TOptional<float> { return -Limit(); }),
            TAttribute<TOptional<float>>::CreateLambda([Limit]() -> TOptional<float> { return Limit(); }),
            TAttribute<FText>::CreateLambda([bX, Limit]
            {
                return FText::Format(bX ? LOCTEXT("StartXHelp", "Старт вдоль X. От {0} до {1} м.")
                    : LOCTEXT("StartYHelp", "Старт вдоль Y. От {0} до {1} м."), FText::AsNumber(-Limit()), FText::AsNumber(Limit()));
            }),
            TAttribute<float>::CreateLambda([this, &Entry, RegimentIndex, bX]
            {
                const auto Position = MissionStartingPosition(RegimentIndex, Entry, Draft.Field);
                return bX ? Position.x : Position.y;
            }),
            SSpinBox<float>::FOnValueChanged::CreateLambda([this, &Entry, bX](float Value)
            {
                auto& Coordinate = bX ? Entry.StartX : Entry.StartY;
                Coordinate = Value;
                ClearPresetNotice();
            }));
    };

    return SNew(SBorder)
        .BorderImage(&RosterRow)
        .IsEnabled_Lambda([&Entry] { return Entry.bEnabled; })
        .Padding(FMargin(12, 4))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, ColumnGap, 0)
            [
                SNew(SBox).WidthOverride(DeploymentNumberWidth).HAlign(HAlign_Center)
                [MakeText(RegimentNumber(RegimentIndex), 18, FSlateColor(Ink), true)]
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, ColumnGap, 0)
            [
                MakeGroupInput(RegimentIndex, Entry, GroupWidth,
                    FSimpleDelegate::CreateSP(this, &SRegimentMissionHud::ClearPresetNotice))
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, ColumnGap, 0)
            [MakeCoordinate(true)]
            + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, ColumnGap, 0)
            [MakeCoordinate(false)]
            + SHorizontalBox::Slot().AutoWidth()
            [
                SNew(SBox).IsEnabled_Lambda([&Entry] { return Entry.StartX.has_value() || Entry.StartY.has_value(); })
                [
                    MakeControl(LOCTEXT("AutoStart", "Авто"), LOCTEXT("AutoStartHelp", "Вернуть стандартную точку полка"),
                        AutoPositionWidth, PresetControlHeight, FSlateColor(ControlTint),
                        FOnClicked::CreateLambda([this, &Entry]
                        {
                            Entry.StartX.reset();
                            Entry.StartY.reset();
                            ClearPresetNotice();
                            return FReply::Handled();
                        }), true)
                ]
            ]
        ];
}

TSharedRef<SWidget> SRegimentMissionHud::MakeMarchStatus()
{
    const auto Selectors = SNew(SHorizontalBox).Visibility(EVisibility::SelfHitTestInvisible);
    for (int32 Slot = 0; Slot < MissionMaxRegimentsPerTeam; ++Slot)
    {
        Selectors->AddSlot().AutoWidth().Padding(Slot == 0 ? 0.f : 5.f, 0, 0, 0)
        [
            MakeRegimentSelector(uint64(MissionRosterIndex(0, Slot) + 1))
        ];
    }
    return SNew(SBorder)
        .BorderImage(&MissionHudSlate::Panel)
        .Visibility(EVisibility::SelfHitTestInvisible)
        .Padding(FMargin(16, 10))
        [
            SNew(SHorizontalBox)
            .Visibility(EVisibility::SelfHitTestInvisible)
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 16, 0)
            [
                SNew(SBox)
                .Visibility(EVisibility::SelfHitTestInvisible)
                .WidthOverride(288.f)
                [
                    SNew(SVerticalBox)
                    .Visibility(EVisibility::SelfHitTestInvisible)
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        MissionHudSlate::MakeText(TAttribute<FText>::CreateLambda([this] { return MissionHudSlate::MarchTitle(Stage); }),
                            19, TAttribute<FSlateColor>::CreateLambda([this]() -> FSlateColor
                            {
                                return Stage == EMissionHudStage::EnemyFound ? MissionHudSlate::Orange : MissionHudSlate::Brass;
                            }), true)
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
                    [
                        MissionHudSlate::MakeText(TAttribute<FText>::CreateLambda([this]
                            {
                                if (!MarchNotice.IsEmpty())
                                    return MarchNotice;
                                if (Stage == EMissionHudStage::EnemyFound)
                                    return bCanResume ? LOCTEXT("OrderReady", "Противник замечен. Уточните маршруты и нажмите «К сближению».")
                                        : LOCTEXT("OrderNeeded", "Противник замечен. Укажите точку для полка.");
                                return MissionHudSlate::MarchDetail(Stage);
                            }),
                            14, FSlateColor(MissionHudSlate::Muted))
                    ]
                ]
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
            [
                SNew(SBox).MaxDesiredWidth(280.f)
                [
                    SNew(SScrollBox).Orientation(Orient_Horizontal)
                    + SScrollBox::Slot()[Selectors]
                ]
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12, 0, 0, 0)
            [
                SNew(SBox)
                .Visibility_Lambda([this] { return Draft.bRegimentTactics && SelectedRegiment
                    ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
                [
                    MissionHudSlate::MakeControl(TAttribute<FText>::CreateLambda([this]
                    {
                        if (MarchCrossingPosition > 0)
                            return FText::Format(LOCTEXT("CrossingQueuePosition", "Переправа · № {0}"), MarchCrossingPosition);
                        if (MarchDeploymentSeconds > 0)
                            return FText::Format(LOCTEXT("DeployingMarchRegiment", "Развёртывание · {0} с"), MarchDeploymentSeconds);
                        return bTravelColumn ? LOCTEXT("MarchColumnAction", "Колонна · развернуть")
                                             : LOCTEXT("MarchLineAction", "Линия · в колонну");
                    }), LOCTEXT("MarchPostureHint", "Колонна идёт быстрее. Линия готова к столкновению. Повторное нажатие отменяет развёртывание."),
                        227.f, 40.f, FSlateColor(MissionHudSlate::ControlTint), FOnClicked::CreateLambda([this]
                        {
                            if (OnToggleMarchPosture)
                                OnToggleMarchPosture();
                            return FReply::Handled();
                        }), false)
                ]
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0, 0, 0)
            [
                SNew(SBox)
                .Visibility_Lambda([this] { return Stage == EMissionHudStage::EnemyFound
                    ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
                .IsEnabled_Lambda([this] { return bCanResume; })
                [
                    MissionHudSlate::MakeControl(LOCTEXT("ResumeMarch", "К сближению"),
                        LOCTEXT("ResumeMarchHint", "Отправить полки по указанным маршрутам"),
                        210.f, 40.f, FSlateColor(MissionHudSlate::SelectedTint), FOnClicked::CreateLambda([this]
                        {
                            if (OnResumeMarch)
                                OnResumeMarch();
                            return FReply::Handled();
                        }), false)
                ]
            ]
        ];
}

TSharedRef<SWidget> SRegimentMissionHud::MakeRegimentSelector(uint64 RegimentId)
{
    const FText Number = MissionHudSlate::RegimentNumber(int32(RegimentId) - 1);
    return SNew(SBox)
        .Visibility_Lambda([this, RegimentId]
        {
            return Draft.Roster[int32(RegimentId) - 1].bEnabled ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
        })
        [
            MissionHudSlate::MakeControl(Number,
                FText::Format(LOCTEXT("SelectRegiment", "Выбрать синий полк {0}"), Number), 52.f, 40.f,
                TAttribute<FSlateColor>::CreateLambda([this, RegimentId]() -> FSlateColor
                {
                    return SelectedRegiment == RegimentId ? MissionHudSlate::SelectedTint : MissionHudSlate::ControlTint;
                }),
                FOnClicked::CreateLambda([this, RegimentId]
                {
                    if (OnSelectRegiment)
                        OnSelectRegiment(RegimentId);
                    return FReply::Handled();
                }), false)
        ];
}

TSharedRef<SWidget> SRegimentMissionHud::MakeMarchHelp()
{
    return SNew(SBorder)
        .BorderImage(&MissionHudSlate::Panel)
        .Visibility(EVisibility::SelfHitTestInvisible)
        .Padding(FMargin(12, 7, 7, 7))
        [
            SNew(SHorizontalBox)
            .Visibility(EVisibility::SelfHitTestInvisible)
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 14, 0)
            [
                MissionHudSlate::MakeText(TAttribute<FText>::CreateLambda([this] {
                    if (Draft.bRegimentTactics && battle::MarchHasWaterCrossings(Draft.Terrain))
                        return LOCTEXT("MarchCrossingHelp", "ЛКМ — полк или маршрут  ·  Shift — группа  ·  Ctrl + ЛКМ за рекой — очередь и развёртывание");
                    return LOCTEXT("MarchHelp", "ЛКМ по полку — выбрать  ·  ЛКМ по карте — маршрут  ·  Shift + ЛКМ — всей группе");
                }),
                    14, FSlateColor(MissionHudSlate::Muted))
            ]
            + SHorizontalBox::Slot().AutoWidth()
            [
                MissionHudSlate::MakeControl(LOCTEXT("ReturnToSetup", "К составу"),
                    LOCTEXT("ReturnToSetupHelp", "Завершить поход и вернуться к выбору состава (Esc)"),
                    128.f, 36.f, FSlateColor(MissionHudSlate::ControlTint), FOnClicked::CreateLambda([this]
                    {
                        if (OnReturnToSetup)
                        {
                            OnReturnToSetup();
                        }
                        return FReply::Handled();
                    }), false)
            ]
        ];
}

#undef LOCTEXT_NAMESPACE
