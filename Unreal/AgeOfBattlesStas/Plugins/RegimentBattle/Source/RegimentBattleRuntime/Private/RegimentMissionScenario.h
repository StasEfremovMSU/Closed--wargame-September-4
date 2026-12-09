#pragma once

#include "RegimentMissionPreset.h"
#include "Containers/Map.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Navigation.h"
#include "battle/World.h"
THIRD_PARTY_INCLUDES_END

enum class EMissionDeployment { MarchContact, AuthoredStart };
struct FRegimentEraInfantryProfile;
struct FRegimentEraTroop;
struct FRegimentMissionInfantry
{
    const FRegimentEraInfantryProfile* Profile = nullptr;
    bool bLooseOrder = false;
    const FRegimentEraTroop* Mounted = nullptr;
    bool bAvalanche = false;
};

int32 MissionFigureCount(const FMissionRoster&, bool bArmyStaff = false);
int32 MissionFigureCount(const FMissionPreset&, bool bArmyStaff = false);
TOptional<int32> FindInvalidScaledDeployment(const FMissionPreset&);
battle::GridNavigationService MakeMissionNavigation(const std::vector<battle::Obstacle>&, battle::MarchField);
std::vector<battle::MarchRegiment> MakeMissionOpening(const FMissionRoster&, battle::MarchTerrain,
    battle::MarchField Field = {}, int32 FigureTarget = 0);
std::vector<battle::MarchRegiment> MakeMissionOpening(const FMissionPreset&);
battle::Scenario BuildMissionBattle(const FMissionRoster&, std::span<const battle::MarchRegiment>,
    battle::MarchTerrain Terrain = battle::MarchTerrain::River,
    EMissionDeployment DeploymentMode = EMissionDeployment::MarchContact,
    bool bRegimentTactics = false, battle::MarchField Field = {}, int32 FigureTarget = 0,
    bool bLinearInfantry = false, bool bArmyStaff = false,
    std::span<const FRegimentMissionInfantry> InfantrySetup = {}, bool bReverseFacing = false);
battle::Scenario BuildPresetBattle(const FMissionPreset&, std::span<const battle::MarchRegiment>, EMissionDeployment,
                                  std::span<const battle::SceneryCover> ScreenCover = {});
battle::Scenario BuildPresetBattle(const FMissionPreset&, std::span<const battle::MarchRegiment>, EMissionDeployment,
                                  std::span<const battle::SceneryCover> ScreenCover,
                                  TMap<uint64, battle::RegimentId>* AuthoredCompanies);
