#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

enum class ERegimentOfficerInputAction : uint8
{
    Forward, Backward, Left, Right, TurnLeft, TurnRight, Run, Jump, Attack, Parry, Camera, Shove, BattleCry, PickUpStandard, Count
};

class FRegimentOfficerSettings
{
public:
    static constexpr float MinMouse = .25f;
    static constexpr float MaxMouse = 2.5f;
    static constexpr int32 ActionCount = int32(ERegimentOfficerInputAction::Count);

    FRegimentOfficerSettings();
    const FKey& Key(ERegimentOfficerInputAction Action) const { return Keys[int32(Action)]; }
    const FKey& StationPrimary() const
    {
        // E leaves the station, even if the officer uses it for attack on foot.
        const auto& Attack = Key(ERegimentOfficerInputAction::Attack);
        return Attack == EKeys::E ? EKeys::LeftMouseButton : Attack;
    }
    bool HasBinding(const FKey& Key) const;
    bool Bind(ERegimentOfficerInputAction Action, const FKey& Key);
    float Mouse() const { return MouseMultiplier; }
    void SetMouse(float Multiplier);
    bool IsFirstPerson() const { return bFirstPerson; }
    void SetFirstPerson(bool bEnabled) { bFirstPerson = bEnabled; }
    bool StationaryThreatFacing() const { return bStationaryThreatFacing; }
    void SetStationaryThreatFacing(bool bEnabled) { bStationaryThreatFacing = bEnabled; }
    bool ShowContextHints() const { return bShowContextHints; }
    void SetShowContextHints(bool bEnabled) { bShowContextHints = bEnabled; }
    bool ManualPowerRing() const { return bManualPowerRing; }
    bool DeathRingApproach() const { return bDeathRingApproach; }
    void SetMagicCircleAutomation(bool bManualPower, bool bDeathApproach)
    {
        bManualPowerRing = bManualPower;
        bDeathRingApproach = bDeathApproach;
    }
    static FText ActionLabel(ERegimentOfficerInputAction Action);
    void Load(const FString& Filename);
    void Save(const FString& Filename) const;

private:
    FKey Keys[ActionCount];
    float MouseMultiplier = 1.f;
    bool bFirstPerson = true;
    bool bStationaryThreatFacing = true;
    bool bShowContextHints = true;
    bool bManualPowerRing = false;
    bool bDeathRingApproach = true;
};

FRegimentOfficerSettings& RegimentOfficerSettings();
void SaveRegimentOfficerSettings();
