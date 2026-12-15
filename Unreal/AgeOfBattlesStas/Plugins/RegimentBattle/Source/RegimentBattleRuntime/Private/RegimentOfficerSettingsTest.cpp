#include "RegimentOfficerSettings.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRegimentOfficerSettingsTest, "RegimentBattle.Presentation.OfficerSettings",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRegimentOfficerSettingsTest::RunTest(const FString&)
{
    using Action = ERegimentOfficerInputAction;
    FRegimentOfficerSettings Settings;
    TestTrue(TEXT("First person is the default on possession"), Settings.IsFirstPerson());
    TestTrue(TEXT("Stationary threat facing is enabled by default"), Settings.StationaryThreatFacing());
    TestTrue(TEXT("Context hints are enabled by default"), Settings.ShowContextHints());
    TestFalse(TEXT("The Power Ring can cast automatically by default"), Settings.ManualPowerRing());
    TestTrue(TEXT("The Death Ring approaches at full mana by default"), Settings.DeathRingApproach());
    TestEqual(TEXT("V switches the view by default"), Settings.Key(Action::Camera), EKeys::V);
    TestEqual(TEXT("Previous mouse attack by default"), Settings.Key(Action::Attack), EKeys::LeftMouseButton);
    TestFalse(TEXT("Protects the existing regiment panel shortcut"), Settings.Bind(Action::Jump, EKeys::Tab));
    TestFalse(TEXT("Cannot share a key with a different personal action"), Settings.Bind(Action::Jump, EKeys::W));
    TestTrue(TEXT("An unused key can be assigned to a personal action"), Settings.Bind(Action::Jump, EKeys::J));
    Settings.SetMouse(1.75f);
    Settings.SetFirstPerson(false);
    Settings.SetStationaryThreatFacing(false);
    Settings.SetShowContextHints(false);
    Settings.SetMagicCircleAutomation(true, false);
    const FString Filename = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("OfficerSettings"), TEXT(".ini"));
    Settings.Save(Filename);
    FRegimentOfficerSettings Loaded;
    Loaded.Load(Filename);
    TestEqual(TEXT("Jump binding persists"), Loaded.Key(Action::Jump), EKeys::J);
    TestEqual(TEXT("Mouse sensitivity persists"), Loaded.Mouse(), 1.75f);
    TestFalse(TEXT("The shoulder view choice persists"), Loaded.IsFirstPerson());
    TestFalse(TEXT("Choosing to disable threat facing persists"), Loaded.StationaryThreatFacing());
    TestFalse(TEXT("Dismissing hints persists"), Loaded.ShowContextHints());
    TestTrue(TEXT("Manual Power Ring casting persists"), Loaded.ManualPowerRing());
    TestFalse(TEXT("Disabling the Death Ring approach persists"), Loaded.DeathRingApproach());

    FConfigFile Legacy;
    Legacy.SetString(TEXT("OfficerControls"), TEXT("Jump"), TEXT("V"));
    Legacy.Write(Filename, false);
    Loaded.Load(Filename);
    TestTrue(TEXT("Older settings default to stationary threat facing"), Loaded.StationaryThreatFacing());
    TestTrue(TEXT("Older settings allow hints"), Loaded.ShowContextHints());
    TestFalse(TEXT("Older settings allow automatic Power Ring casting"), Loaded.ManualPowerRing());
    TestTrue(TEXT("Older settings allow the full-mana Death Ring approach"), Loaded.DeathRingApproach());
    TestEqual(TEXT("An existing V binding stays with its original action"), Loaded.Key(Action::Jump), EKeys::V);
    TestTrue(TEXT("A legacy profile receives a free view key"),
        Loaded.Key(Action::Camera).IsValid() && Loaded.Key(Action::Camera) != EKeys::V);
    TestEqual(TEXT("I shoves by default"), Settings.Key(Action::Shove), EKeys::I);
    TestEqual(TEXT("O cries by default"), Settings.Key(Action::BattleCry), EKeys::O);
    TestEqual(TEXT("P picks up the standard by default"), Settings.Key(Action::PickUpStandard), EKeys::P);
    Legacy.SetString(TEXT("OfficerControls"), TEXT("Attack"), TEXT("I"));
    Legacy.SetString(TEXT("OfficerControls"), TEXT("Camera"), TEXT("O"));
    Legacy.SetString(TEXT("OfficerControls"), TEXT("Right"), TEXT("Zero"));
    Legacy.Write(Filename, false);
    Loaded.Load(Filename);
    TestEqual(TEXT("A legacy profile's implicit P stays with shove"), Loaded.Key(Action::Shove), EKeys::P);
    TestEqual(TEXT("A legacy profile keeps its other implicit combat key"), Loaded.Key(Action::BattleCry), EKeys::F1);
    TestEqual(TEXT("Pickup gets the next available binding when P was an implicit fallback"),
        Loaded.Key(Action::PickUpStandard), EKeys::F2);
    Legacy.SetString(TEXT("OfficerControls"), TEXT("Parry"), TEXT("P"));
    Legacy.Write(Filename, false);
    Loaded.Load(Filename);
    TestEqual(TEXT("New actions do not reset an older I binding"), Loaded.Key(Action::Attack), EKeys::I);
    TestEqual(TEXT("New actions do not reset an older O view binding"), Loaded.Key(Action::Camera), EKeys::O);
    TestEqual(TEXT("Previously allowed 0 still works"), Loaded.Key(Action::Right), EKeys::Zero);
    TestEqual(TEXT("The new shortcut preserves a saved P binding"), Loaded.Key(Action::Parry), EKeys::P);
    TestTrue(TEXT("Both new actions fall back to unique unused keys"),
        Loaded.Key(Action::Shove) != EKeys::I && Loaded.Key(Action::BattleCry) != EKeys::O &&
        Loaded.Key(Action::Shove) != Loaded.Key(Action::BattleCry));
    TestTrue(TEXT("The pickup shortcut migrates to an unused key"),
        Loaded.Key(Action::PickUpStandard).IsValid() && Loaded.Key(Action::PickUpStandard) != EKeys::P &&
        Loaded.Key(Action::PickUpStandard) != Loaded.Key(Action::Shove) &&
        Loaded.Key(Action::PickUpStandard) != Loaded.Key(Action::BattleCry));
    TestFalse(TEXT("New binding protects spellbook"), Loaded.Bind(Action::Shove, EKeys::U));
    TestFalse(TEXT("New binding cannot reuse a movement key"), Loaded.Bind(Action::Shove, EKeys::W));
    TestFalse(TEXT("Shove cannot rebind the fullscreen toggle"), Loaded.Bind(Action::Shove, EKeys::F11));
    TestFalse(TEXT("Cry cannot rebind the fullscreen toggle"), Loaded.Bind(Action::BattleCry, EKeys::F11));
    TestTrue(TEXT("Shove may be rebound to a spare key"), Loaded.Bind(Action::Shove, EKeys::F12));
    TestTrue(TEXT("Cry may be rebound to a spare mouse key"), Loaded.Bind(Action::BattleCry, EKeys::ThumbMouseButton));
    TestTrue(TEXT("Pickup may be rebound to a spare mouse key"), Loaded.Bind(Action::PickUpStandard, EKeys::ThumbMouseButton2));
    Loaded.Save(Filename);
    Loaded.Load(Filename);
    TestEqual(TEXT("Custom shove survives settings round trip"), Loaded.Key(Action::Shove), EKeys::F12);
    TestEqual(TEXT("Custom cry survives settings round trip"), Loaded.Key(Action::BattleCry), EKeys::ThumbMouseButton);
    TestEqual(TEXT("Custom pickup survives settings round trip"), Loaded.Key(Action::PickUpStandard), EKeys::ThumbMouseButton2);
    Legacy.SetString(TEXT("OfficerControls"), TEXT("Shove"), TEXT("F11"));
    Legacy.Write(Filename, false);
    Loaded.Load(Filename);
    TestTrue(TEXT("An older conflicting combat binding migrates to a spare key"),
        Loaded.Key(Action::Shove).IsValid() && Loaded.Key(Action::Shove) != EKeys::F11);
    TestEqual(TEXT("Reserved-key migration preserves the existing attack binding"), Loaded.Key(Action::Attack), EKeys::I);
    GConfig->UnloadFile(Filename);
    IFileManager::Get().Delete(*Filename, false, true);
    Settings.SetMouse(99.f);
    TestEqual(TEXT("Clamps unusably large sensitivity"), Settings.Mouse(), FRegimentOfficerSettings::MaxMouse);
    return true;
}
#endif
