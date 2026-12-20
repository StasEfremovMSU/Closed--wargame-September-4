#include "RegimentMissionAuthoring.h"
#include "RegimentMergon.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Formation.h"
THIRD_PARTY_INCLUDES_END

#define LOCTEXT_NAMESPACE "RegimentMissionAuthoring"

namespace
{
FString SpawnLabel(const FMissionAuthoringSpawn& Spawn)
{
    if (Spawn.IndividualSlot != INDEX_NONE)
        return Spawn.Name;
    return FString::Printf(TEXT("regiments[%d]"), Spawn.Slot);
}

void AddDiagnostic(FMissionAuthoringPreview& Preview, EMissionAuthoringIssue Kind, const FMissionAuthoringSpawn& Spawn,
    const FText& Message, int32 Other = INDEX_NONE)
{
    Preview.Diagnostics.Add({Kind, Spawn.Slot, Other, FText::Format(LOCTEXT("AtSlot", "{0} · {1}"),
        FText::AsCultureInvariant(SpawnLabel(Spawn)), Message)});
}

FText PositionText(battle::Vec3 Position)
{
    return FText::AsCultureInvariant(FString::Printf(TEXT("(%.1f, %.1f) м"), Position.x, Position.y));
}

void FindDeploymentDiagnostics(FMissionAuthoringPreview& Preview, const FMissionRoster& Roster)
{
    for (int32 Index = 0; Index < Preview.Spawns.Num(); ++Index)
    {
        const auto& Spawn = Preview.Spawns[Index];
        const auto& Position = Spawn.Requested.position;
        const auto Limits = battle::TerrainFieldInset({Preview.Field.HalfWidth(), Preview.Field.HalfHeight()},
            Spawn.Requested.yaw, Spawn.Size.depth_m / 2.f, Spawn.Size.width_m / 2.f);
        if (FMath::Abs(Position.x) > Limits.x || FMath::Abs(Position.y) > Limits.y)
            AddDiagnostic(Preview, EMissionAuthoringIssue::OutOfBounds, Spawn, FText::Format(
                LOCTEXT("FootprintOutside", "Старт в точке {0} выходит за край поля."), PositionText(Position)));

        for (int32 AreaIndex = 0; AreaIndex < Preview.Terrain.Num(); ++AreaIndex)
        {
            const auto& Area = Preview.Terrain[AreaIndex];
            if (battle::TerrainBlocksMovement(Area) && battle::TerrainAreaOverlaps(
                Area, Spawn.Requested, Spawn.Size.depth_m / 2.f, Spawn.Size.width_m / 2.f))
            {
                AddDiagnostic(Preview, EMissionAuthoringIssue::Obstructed, Spawn, FText::Format(
                    LOCTEXT("FootprintHitsTerrain", "Старт в точке {0} пересекает препятствие №{1}."),
                    PositionText(Position), AreaIndex + 1));
            }
        }
        for (int32 OtherIndex = 0; OtherIndex < Index; ++OtherIndex)
        {
            const auto& Other = Preview.Spawns[OtherIndex];
            if (battle::RectanglesOverlap(Spawn.Requested, Spawn.Size, Other.Requested, Other.Size))
            {
                AddDiagnostic(Preview, EMissionAuthoringIssue::Overlap, Spawn, FText::Format(
                    LOCTEXT("FootprintsOverlap", "Старт {0} пересекается с позицией {1}."),
                    PositionText(Position), FText::AsCultureInvariant(SpawnLabel(Other))), Other.Slot);
            }
        }
        if (Spawn.Actual.position != Position || Spawn.Actual.yaw != Spawn.Requested.yaw)
        {
            AddDiagnostic(Preview, EMissionAuthoringIssue::Relocated, Spawn, FText::Format(
                LOCTEXT("Relocated", "Запрошенный старт {0}, старт в бою {1}, разворот {2}°."),
                PositionText(Position), PositionText(Spawn.Actual.position),
                FText::AsNumber(FMath::RoundToInt(FMath::RadiansToDegrees(Spawn.Actual.yaw)))));
        }
        if (Spawn.Slot != INDEX_NONE && Roster[Spawn.Slot].Total() == Roster[Spawn.Slot].CommandStaffCount())
            AddDiagnostic(Preview, EMissionAuthoringIssue::EmptyFormation, Spawn,
                LOCTEXT("EmptyFormation", "Полк состоит только из командного состава."));
    }
}
}

TOptional<FMissionAuthoringPreview> BuildMissionAuthoringPreview(const FMissionPreset& Preset, FText& OutError)
{
    if (!RegimentMissionPresets::Validate(Preset, OutError))
        return {};

    FMissionAuthoringPreview Preview;
    Preview.Field = Preset.Field;
    Preview.bTactical = Preset.StartsInBattle();
    if (const auto* Layout = RegimentMergon::FindLayout(Preset.Id))
        Preview.bPositiveYDown = Layout->Fortress.IsSet();
    const bool bStoryOpening = Preset.IsReadOnly() && RegimentMergon::FindEpisode(Preset.Id);
    const auto Opening = MakeMissionOpening(Preset);
    const auto AddIndividuals = [&](const battle::World* World)
    {
        for (int32 Team = 0; Team < 2; ++Team)
            for (int32 Slot = 0; Slot < MissionIndividualSlots; ++Slot)
            {
                const auto& Entry = Preset.Individuals[Team][Slot];
                const auto* Profile = MissionIndividualProfile(Entry.Kind);
                if (!Profile)
                    continue;
                const auto Pose = MissionIndividualPose(Preset, Team, Slot);
                const auto* Unit = World ? battle::FindUnit(*World, MissionIndividualId(Team, Slot)) : nullptr;
                Preview.Spawns.Add({INDEX_NONE, 0, Profile->Name.ToString(), Pose, Unit ? Unit->pose : Pose,
                    MissionIndividualFootprint(Entry.Kind), Team, Slot});
            }
    };
    if (Preview.bTactical)
    {
        auto Created = battle::CreateWorld(BuildPresetBattle(Preset, Opening, EMissionDeployment::AuthoredStart), 42);
        if (!Created)
        {
            OutError = LOCTEXT("WorldRejected", "Симуляция отклонила расстановку. Проверьте состав полков и проходимость стартов.");
            return {};
        }
        const auto& World = Created.value;
        for (const auto& Area : World.scenario.obstacles)
            Preview.Terrain.Add(Area);
        Preview.Hill = World.scenario.hill;
        Preview.Objective = World.scenario.objective;
        if (IsCrestObjective(Preset.Objective.Goal) && Preview.Hill)
            Preview.Crest = battle::HillObjectiveCrest(*Preview.Hill);
        for (const auto& Company : Opening)
        {
            const auto* Regiment = battle::FindRegiment(World, Company.id);
            if (!Regiment)
                continue;
            const int32 Slot = int32(Company.id.value - 1);
            const auto& Entry = Preset.Roster[Slot];
            if (bStoryOpening && Entry.ArrivalSeconds > 0)
                continue;
            const auto& Name = std::ranges::find(World.scenario.regiments, Company.id, &battle::RegimentSpec::id)->name;
            Preview.Spawns.Add({Slot, MissionGroup(Slot, Entry), UTF8_TO_TCHAR(Name.c_str()),
                Company.pose, Regiment->pose, battle::Footprint(*Regiment)});
        }
        AddIndividuals(&World);
    }
    else
    {
        auto Areas = battle::MarchTerrainAreas(Preset.Terrain, Preset.Field);
        if (Preview.bPositiveYDown)
            RegimentMergon::AppendTerrain(Preset.Id, Areas);
        for (const auto& Area : Areas)
            Preview.Terrain.Add(Area);
        Preview.Hill = battle::MarchHill(Preset.Terrain, Preset.Field);
        for (const auto& Company : Opening)
        {
            const int32 Slot = int32(Company.id.value - 1);
            const auto& Entry = Preset.Roster[Slot];
            const auto Formation = Company.ActiveFormation();
            const uint32 Files = FMath::Min(Formation.columns, Company.figure_count);
            const uint32 Ranks = FMath::DivideAndRoundUp(Company.figure_count, Files);
            const float Padding = 2.f * Formation.body_radius_m;
            Preview.Spawns.Add({Slot, MissionGroup(Slot, Entry), FString(), Company.pose, Company.pose,
                {(Files - 1) * Formation.spacing_m + Padding, (Ranks - 1) * Formation.spacing_m + Padding}});
        }
        AddIndividuals(nullptr);
    }
    FindDeploymentDiagnostics(Preview, Preset.Roster);
    return Preview;
}

#undef LOCTEXT_NAMESPACE
