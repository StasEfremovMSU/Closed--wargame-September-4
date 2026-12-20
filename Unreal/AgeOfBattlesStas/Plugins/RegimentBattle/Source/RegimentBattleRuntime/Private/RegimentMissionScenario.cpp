#include "RegimentMissionScenario.h"
#include "RegimentHeroism.h"
#include "RegimentSinenaLayout.h"
#include "RegimentMergon.h"
#include "RegimentCommanderProfiles.h"
#include "RegimentMissionTutorial.h"
#include "Internationalization/Internationalization.h"
#include "RegimentEraCatalog.h"
#include "RegimentBattlePlayback.h"

THIRD_PARTY_INCLUDES_START
#include "battle/Combat.h"
#include "battle/Formation.h"
#include "battle/FortressEquipment.h"
THIRD_PARTY_INCLUDES_END

namespace
{
constexpr float FigureRadius = .25f;
constexpr float Spacing = 1.1f;
constexpr int32 TeamCount = MissionRegimentCount / MissionRegimentsPerTeam;
constexpr int32 GroupCount = TeamCount * MissionGroupsPerTeam;
constexpr uint64 FirstMagicCircleRegimentId = MissionRosterCapacity + GroupCount + TeamCount + 1;
constexpr uint64 FirstFortressPostRegimentId = FirstMagicCircleRegimentId + TeamCount;
constexpr int32 ArmyBodyguards = 4;
constexpr int32 ArmyAdjutants = 4;
constexpr int32 ArmyStaffCount = ArmyBodyguards + ArmyAdjutants + 1;
constexpr uint64 MinimumUnitIdStride = 128;
constexpr int32 CircleMageCount = 5;
// The northwest citadel tower is the only one with an open casting gallery.
constexpr std::size_t DaykanCastingTower = 1;

battle::Pose DaykanCastingPose(const battle::MarchFortress& Fortress)
{
    auto Center = battle::MarchFortressTowers(Fortress)[DaykanCastingTower];
    Center.z += battle::MarchFortressTowerWalkHeight(Fortress);
    return {Center, battle::Pi};
}
using FMissionMagicCircles = std::array<TConstArrayView<battle::MagicSchool>, TeamCount>;

bool IsBansrot(const FRegimentEraFaction* Faction)
{
    return Faction && Faction->Id == RegimentEraCatalog::BansrotFactionId;
}

battle::BansrotProfile BansrotInfantryProfile(FName Archetype)
{
    if (Archetype == TEXT("bansrot_chain"))
        return battle::BansrotProfile::Chain;
    if (Archetype == TEXT("bansrot_flail"))
        return battle::BansrotProfile::Flail;
    return battle::BansrotProfile::Sword;
}

static_assert(MissionGroupsPerTeam == battle::MarchCrossings.size());

battle::Vec3 RallyStation(int32 Index, int32 Team, battle::FormationFootprint Size, battle::MarchField Field)
{
    const int32 Position = Index % MissionRegimentsPerTeam;
    const int32 Rank = Position % MissionDefaultRegimentsPerGroup;
    const auto& Crossing = battle::MarchCrossings[Position / MissionDefaultRegimentsPerGroup];
    // Each block uses a different station along the same lane.
    const float RearInset = (Rank == 0 ? 21.f : 8.f) + 26.f * (Index / MissionRegimentCount);
    const float RearLimit = FMath::Max(0.f, std::floor(Field.HalfWidth() - std::hypot(Size.width_m, Size.depth_m) * .5f));
    const float SideLimit = FMath::Max(0.f, std::floor(Field.HalfHeight() - std::max(Size.width_m, Size.depth_m) * .5f));
    const float LateralOffset = Crossing.half_width + (Crossing.ford ? 4.f : 2.f);
    const float Rear = std::clamp(Field.HalfWidth() - RearInset, 0.f, RearLimit);
    const float Side = std::clamp(Crossing.y + (Rank == 0 ? LateralOffset : -LateralOffset),
        -SideLimit, SideLimit);
    return {(Team == 0 ? -1.f : 1.f) * Rear, Side, 0.f};
}

int32 NavigationSpacing(battle::MarchField Field)
{
    if (Field.width_m >= 720 && Field.height_m >= 480)
        return 3;
    return Field.width_m >= 400 && Field.height_m >= 250 ? 2 : 1;
}

float SnapToNavigationCell(float Coordinate, int32 Extent, float CellSpacing)
{
    const float Origin = -Extent * .5f;
    return std::round((Coordinate - Origin) / CellSpacing) * CellSpacing + Origin;
}

struct FDeployment
{
    battle::Pose Pose;
    battle::FormationFootprint Size;
};

std::optional<battle::Pose> FindDeployment(battle::Pose Anchor, battle::FormationFootprint Size,
    const battle::GridNavigationService& Navigation, std::span<const FDeployment> Deployed,
    battle::MarchTerrain Terrain, battle::MarchField Field, const battle::MarchFortress* Courtyard = nullptr,
    const battle::MarchFortress* OuterCurtain = nullptr)
{
    const bool bHasRiver = battle::MarchHasWaterCrossings(Terrain);
    const auto GridHeading = [](float Yaw)
    {
        constexpr float QuarterTurn = battle::Pi * .5f;
        return std::round(Yaw / QuarterTurn) * QuarterTurn;
    };
    const auto Fits = [&](battle::Pose Pose)
    {
        if (bHasRiver && std::abs(Anchor.position.x) >= battle::MarchCrossingBankX(Terrain) &&
            (Pose.position.x * (Anchor.position.x < 0.f ? -1.f : 1.f)) < battle::MarchCrossingBankX(Terrain))
            return false;
        if (std::abs(Pose.position.x) > Field.HalfWidth() ||
            std::abs(Pose.position.y) > Field.HalfHeight())
            return false;
        if (Courtyard &&
            (std::abs(Pose.position.x - Courtyard->center.x) >= Courtyard->half_width - Courtyard->wall_half_thickness ||
             std::abs(Pose.position.y - Courtyard->center.y) >= Courtyard->half_height - Courtyard->wall_half_thickness))
            return false;
        if (OuterCurtain)
        {
            const auto Depth = battle::Forward(Pose.yaw) * (.5f * Size.depth_m);
            const auto Width = battle::Right(Pose.yaw) * (.5f * Size.width_m);
            for (float Side : {-1.f, 1.f})
                for (float Rank : {-1.f, 1.f})
                    if (!battle::InDaykanOuterCurtain(*OuterCurtain, Pose.position + Depth * Rank + Width * Side,
                        OuterCurtain->wall_half_thickness))
                        return false;
        }
        const battle::Pose GridTurn{Pose.position, GridHeading(Pose.yaw)};
        const battle::Pose GridCell{{
            SnapToNavigationCell(Pose.position.x, Field.width_m, NavigationSpacing(Field)),
            SnapToNavigationCell(Pose.position.y, Field.height_m, NavigationSpacing(Field)),
            Pose.position.z}, GridTurn.yaw};
        if (!Navigation.CanTraverse(Pose, GridTurn, Size) || !Navigation.CanTraverse(GridTurn, GridCell, Size))
            return false;
        return std::none_of(Deployed.begin(), Deployed.end(), [&](const FDeployment& Other)
        {
            return battle::RectanglesOverlap(Pose, Size, Other.Pose, Other.Size);
        });
    };

    if (Fits(Anchor))
        return Anchor;
    auto Aligned = Anchor;
    Aligned.yaw = GridHeading(Anchor.yaw);
    if (Fits(Aligned))
        return Aligned;
    const bool bQuarterTurn = std::abs(std::sin(Aligned.yaw)) > .5f;
    const float FieldWidth = bQuarterTurn ? Field.height_m : Field.width_m;
    const float FieldDepth = bQuarterTurn ? Field.width_m : Field.height_m;
    if (Size.depth_m > FieldWidth + 1.f || Size.width_m > FieldDepth + 1.f)
        return std::nullopt;

    const int32 MaxSearchRadius = FMath::Max(Field.width_m, Field.height_m);
    for (int32 Radius = 1; Radius <= MaxSearchRadius; ++Radius)
    {
        for (int32 X = -Radius; X <= Radius; ++X)
        {
            // Test only the perimeter of this search ring.
            const int32 StepY = FMath::Abs(X) == Radius ? 1 : 2 * Radius;
            for (int32 Y = -Radius; Y <= Radius; Y += StepY)
            {
                auto Candidate = Anchor;
                Candidate.position = Anchor.position + battle::Vec3{float(X), float(Y), 0.f};
                if (Fits(Candidate))
                    return Candidate;
            }
        }
    }
    return std::nullopt;
}

FText CircleMageName(battle::MagicSchool School, int32 Index)
{
    switch (School)
    {
    case battle::MagicSchool::Fire: return NSLOCTEXT("RegimentMission", "CircleFireMage", "Маг огня");
    case battle::MagicSchool::Nature: return NSLOCTEXT("RegimentMission", "CircleNatureMage", "Маг живой природы");
    case battle::MagicSchool::Air: return NSLOCTEXT("RegimentMission", "CircleAirMage", "Маг воздуха");
    case battle::MagicSchool::Water: return NSLOCTEXT("RegimentMission", "CircleWaterMage", "Маг воды");
    case battle::MagicSchool::Illusion: return NSLOCTEXT("RegimentMission", "CircleIllusionMage", "Маг иллюзий");
    case battle::MagicSchool::Grave:
        return FText::Format(NSLOCTEXT("RegimentMission", "CircleNecromancer", "Некромант Долгой Ночи {0}"), Index + 1);
    default: return NSLOCTEXT("RegimentMission", "CircleMage", "Маг");
    }
}

const battle::MarchRegiment* ClosestEnemy(const battle::MarchRegiment& Regiment,
    const std::array<const battle::MarchRegiment*, MissionRosterCapacity>& ById)
{
    const battle::MarchRegiment* Result = nullptr;
    float Closest = TNumericLimits<float>::Max();
    for (const auto* Other : ById)
    {
        if (!Other || Other->team == Regiment.team)
            continue;
        const float Distance = battle::Distance(Other->pose.position, Regiment.pose.position);
        if (Distance < Closest)
        {
            Result = Other;
            Closest = Distance;
        }
    }
    return Result;
}

battle::command::OfficerProfile CommanderProfile(battle::OfficerId Id)
{
    battle::command::OfficerProfile Profile;
    Profile.officer = Id;
    Profile.command_radius_m = 75.f;
    Profile.discipline = .8f;
    Profile.tactical_skill = .7f;
    Profile.initiative = .7f;
    Profile.aggression = .65f;
    Profile.leadership = .65f;
    return Profile;
}

battle::command::NodeId ArmyId(int32 Team, int32 RegimentSlots)
{
    return {uint64(RegimentSlots + GroupCount + Team + 1)};
}

constexpr int32 FMissionRosterEntry::* TroopCounts[] = {
    &FMissionRosterEntry::Swords, &FMissionRosterEntry::Archers, &FMissionRosterEntry::Spearmen,
    &FMissionRosterEntry::Mounted
};

int32 TroopCount(const FMissionRosterEntry& Entry)
{
    return Entry.Swords + Entry.Archers + Entry.Spearmen + Entry.Mounted + Entry.PlatformCount;
}

struct FMissionStrength
{
    int32 Troops = 0;
    int32 Staff = 0;
    int32 Platforms = 0;
};

FMissionStrength CountMissionStrength(const FMissionRoster& Roster, bool bArmyStaff = false)
{
    FMissionStrength Count;
    std::array<bool, TeamCount> Teams{};
    std::array<bool, GroupCount> Groups{};
    for (int32 Index = 0; Index < MissionRosterCapacity; ++Index)
    {
        const auto& Entry = Roster[Index];
        if (!Entry.bEnabled)
            continue;
        const auto Resolved = Entry.Clamped();
        if (Resolved.IsSoloFigure() || Resolved.IsTrollCompany())
        {
            Count.Platforms += TroopCount(Resolved); // A fixed deployment slot is excluded from scaling.
            continue;
        }
        Count.Platforms += Resolved.PlatformCount;
        Count.Troops += TroopCount(Resolved) - Resolved.PlatformCount;
        Count.Staff += Resolved.CommandStaffCount();
        const int32 Team = MissionTeam(Index);
        Teams[Team] = true;
        Groups[Team * MissionGroupsPerTeam + MissionGroup(Index, Entry) - 1] = true;
    }
    Count.Staff += int32(std::ranges::count(Teams, true) + std::ranges::count(Groups, true));
    if (bArmyStaff)
        Count.Staff += int32(std::ranges::count(Teams, true)) * ArmyStaffCount;
    return Count;
}

FMissionRoster ResolveMissionRoster(const FMissionRoster& Roster, int32 FigureTarget, bool bArmyStaff = false)
{
    auto Resolved = Roster;
    for (auto& Entry : Resolved)
        Entry = Entry.Clamped();
    if (!FigureTarget)
        return Resolved;

    const auto Original = CountMissionStrength(Roster, bArmyStaff);
    const int32 TroopTarget = FigureTarget - Original.Staff - Original.Platforms;
    if (Original.Troops == 0 || TroopTarget <= Original.Troops)
        return Resolved;

    struct FAllocation
    {
        int32 Slot;
        int32 FMissionRosterEntry::* Role;
        int32 Remainder;
    };
    TArray<FAllocation, TInlineAllocator<MissionRosterCapacity * UE_ARRAY_COUNT(TroopCounts)>> Remainders;
    int32 Allocated = 0;
    for (int32 Slot = 0; Slot < MissionRosterCapacity; ++Slot)
    {
        auto& Entry = Resolved[Slot];
        if (!Entry.bEnabled || Entry.IsSoloFigure() || Entry.IsTrollCompany())
            continue;
        for (auto Role : TroopCounts)
        {
            auto& Count = Entry.*Role;
            if (!Count)
                continue;
            const int64 WeightedCount = int64(Count) * TroopTarget;
            Count = int32(WeightedCount / Original.Troops);
            Allocated += Count;
            Remainders.Add({Slot, Role, int32(WeightedCount % Original.Troops)});
        }
    }
    // Largest remainders get the spare places, with ties resolved by roster and troop order.
    Remainders.StableSort([](const FAllocation& A, const FAllocation& B) { return A.Remainder > B.Remainder; });
    for (int32 Index = 0; Index < TroopTarget - Allocated; ++Index)
    {
        const auto& Item = Remainders[Index];
        ++(Resolved[Item.Slot].*Item.Role);
    }
    return Resolved;
}

battle::FormationSpec MissionFormation(const FMissionRosterEntry& Entry, battle::MarchTerrain Terrain,
    battle::MarchField Field, bool bLinearInfantry, FRegimentMissionInfantry Infantry)
{
    if (Entry.IsSoloFigure())
    {
        const float Radius = Entry.IsDragon() ? 3.2f :
            Entry.Platform == battle::BattlePlatform::Catapult ? 1.8f : .45f;
        return {1, 2.f * Radius, Radius};
    }
    // Keep the full model clear of the adjacent rank, including its crew and harness.
    using battle::BattlePlatform;
    switch (Entry.Platform)
    {
    case BattlePlatform::IndianElephant: return {2, 3.8f, 1.75f};
    case BattlePlatform::AfricanElephant: return {2, 4.5f, 2.05f};
    case BattlePlatform::ScythedChariot: return {2, 6.4f, 2.45f};
    case BattlePlatform::Catapult:
    case BattlePlatform::Ballista:
        return {uint32(Entry.PlatformCount + Entry.CommandStaffCount()), 3.1f, 1.4f};
    case BattlePlatform::FieldGun:
        return {uint32(Entry.PlatformCount + Entry.CommandStaffCount()), 3.8f, 1.7f};
    default: break;
    }
    const int32 Count = TroopCount(Entry) + Entry.CommandStaffCount();
    const int32 SquareColumns = FMath::RoundToInt(FMath::Sqrt(float(Count)));
    const int32 DefaultColumns = Count <= MissionMaxRegiment ? FMath::Clamp(SquareColumns, 3, 7) : SquareColumns;
    const int32 Columns = Entry.FormationFiles > 0 ? FMath::Min(Entry.FormationFiles, Count) : DefaultColumns;
    constexpr float OrdinaryHorseSpacing = 1.8f;
    battle::FormationSpec Formation{uint32(Columns), Entry.bCavalry ? OrdinaryHorseSpacing : Spacing,
        Entry.bCavalry ? .32f : FigureRadius};
    if (Infantry.Mounted)
    {
        static const FName OrcRider(TEXT("orc_cavalry"));
        static const FName OrcVeteranRider(TEXT("orc_veteran_cavalry"));
        static const FName ElfRider(TEXT("elf_cavalry"));
        static const FName ElfBowRider(TEXT("elf_mounted_archers"));
        const auto Archetype = Infantry.Mounted->ArchetypeId;
        if (Archetype == OrcRider || Archetype == OrcVeteranRider)
            Formation.spacing_m = 3.0f;
        else if (Archetype == ElfRider || Archetype == ElfBowRider)
        {
            Formation.spacing_m = 4.1f;
            if (Entry.FormationFiles == 0)
                Formation.columns = FMath::Min(uint32(Count), 2 * Formation.columns);
        }
        else if (Infantry.Mounted->MountClass == ERegimentMountClass::Camel)
            Formation.spacing_m = 1.65f;
    }
    static const FName TrollArchetype(TEXT("orc_trolls"));
    if (Infantry.Profile && Infantry.Profile->Troop.ArchetypeId == TrollArchetype)
    {
        Formation.spacing_m = 2.9f;
        Formation.body_radius_m = 1.0f;
    }
    if (Infantry.Mounted && (Infantry.Mounted->MountedBow || Infantry.Mounted->MountedCrossbow))
        Formation.shape = battle::FormationShape::OpenOrder;
    else if (Entry.bCavalry && Entry.bStartInWedge)
        Formation.shape = battle::FormationShape::Wedge;
    else if (Infantry.bAvalanche)
    {
        Formation.columns = FMath::Min(Formation.columns, uint32(FMath::Max(1, (Count - 1) / 2)));
        Formation.body_radius_m = 1.3f * FigureRadius;
        Formation.shape = battle::FormationShape::Avalanche;
    }
    else if (Infantry.bLooseOrder)
        battle::OpenSkirmishSpacing(Formation);
    else if (bLinearInfantry && !Entry.bCavalry && Entry.FormationFiles == 0)
    {
        const bool bRangedMajority = Infantry.Profile ? Infantry.Profile->Role == ERegimentEraRole::Archers
                                                       : Entry.Archers > Count / 2;
        return battle::LinearInfantryFormation(Formation, uint32(Count), bRangedMajority);
    }
    const auto Crossings = battle::MarchCrossingsFor(Terrain);
    if (Entry.bCavalry && Formation.spacing_m == OrdinaryHorseSpacing && Entry.FormationFiles == 0 && !Crossings.empty())
    {
        const float HalfWidth = std::ranges::min(Crossings, {}, &battle::MarchCrossing::half_width).half_width;
        float OuterLaneEdge = 0.f;
        for (const auto& Crossing : Crossings)
            OuterLaneEdge = FMath::Max(OuterLaneEdge, FMath::Abs(Crossing.y) + Crossing.half_width);
        const float BankClearance = 2.f * (Field.HalfHeight() - FMath::FloorToFloat(OuterLaneEdge) - 1.f);
        const float Available = 2.f * (HalfWidth - Formation.body_radius_m);
        // Wider spacing can add too many ranks to stage beside the crossing. Try tighter spacing
        // before falling back to the original formation for a large company on a narrow field.
        for (const float Pitch : {OrdinaryHorseSpacing, 1.6f, 1.45f})
        {
            auto Candidate = Formation;
            Candidate.spacing_m = Pitch;
            const int32 MaxFiles = FMath::Max(1, FMath::CeilToInt(Available / Pitch));
            Candidate.columns = FMath::Min(Candidate.columns, uint32(MaxFiles));
            const auto Size = battle::Footprint(Candidate, uint32(Count));
            if (Size.width_m < 2.f * HalfWidth && FMath::Max(Size.width_m, Size.depth_m) <= BankClearance)
                return Candidate;
        }
        Formation.spacing_m = 1.2f;
    }
    return Formation;
}

FRegimentMissionInfantry MissionInfantry(const FRegimentEraFaction* Faction, const FMissionRosterEntry& Entry)
{
    using battle::RangedWeapon;
    if (!Faction || Entry.Platform != battle::BattlePlatform::None)
        return {};
    if (Entry.bCavalry)
        return {nullptr, false, RegimentEraCatalog::MountedTroop(*Faction, Entry.MountedClass, Entry.MountedProfile)};
    const FString ProfileId = Entry.InfantryProfile.IsEmpty() && IsBansrot(Faction)
        ? FString(TEXT("bansrot_sword")) : Entry.InfantryProfile;
    if (const auto* Profile = Faction->InfantryProfiles.Find(ProfileId))
    {
        const bool bAvalanche = IsBansrot(Faction) ||
            (Faction->Id == TEXT("orcs") && Profile->Troop.ArchetypeId != FName(TEXT("orc_trolls")));
        return {Profile, !bAvalanche && (Profile->bLooseOrder || (Profile->Role == ERegimentEraRole::Archers &&
            (Profile->Troop.RangedWeapon == RangedWeapon::Bow || Profile->Troop.RangedWeapon == RangedWeapon::Crossbow))),
            nullptr, bAvalanche};
    }
    if (Faction->Id == TEXT("orcs"))
        return {nullptr, false, nullptr, true};
    const bool bDedicatedRanged = Entry.Archers > 0 && Entry.Spearmen == 0 && Entry.Swords == 0;
    const auto* Ranged = bDedicatedRanged ? RegimentEraCatalog::RangedTroop(*Faction, Entry.RangedClass) : nullptr;
    return {nullptr, Ranged && (Ranged->RangedWeapon == RangedWeapon::Bow || Ranged->RangedWeapon == RangedWeapon::Crossbow)};
}

auto MissionInfantrySetup(const FMissionRoster& Roster, const FRegimentEraDefinition* Era, const FRegimentEraFaction* Blue,
    const FRegimentEraFaction* Orange)
{
    std::array<FRegimentMissionInfantry, MissionRosterCapacity> Setup{};
    for (int32 Index = 0; Index < MissionRosterCapacity; ++Index)
        Setup[Index] = MissionInfantry(RegimentEraCatalog::RosterFaction(Era,
            MissionTeam(Index) == 0 ? Blue : Orange, Roster[Index]), Roster[Index]);
    return Setup;
}

int32 RegimentFigureTarget(const FMissionPreset& Preset)
{
    return FMath::Max(0, Preset.FigureTarget - MissionIndividualCount(Preset, 0) - MissionIndividualCount(Preset, 1));
}

FMissionRoster DeploymentRoster(const FMissionPreset& Preset)
{
    auto Roster = Preset.Roster;
    if (Preset.Era.Id == MagicalMedievalEraId)
        for (int32 Index = 0; Index < MissionRosterCapacity; ++Index)
        {
            auto& Entry = Roster[Index];
            const auto& TeamFaction = MissionTeam(Index) == 0 ? Preset.Era.BlueFaction : Preset.Era.OrangeFaction;
            if (Entry.Platform == battle::BattlePlatform::Catapult &&
                Entry.FactionOverride.IsEmpty() && TeamFaction == TEXT("orcs"))
                Entry.FactionOverride = TeamFaction;
        }
    return Roster;
}

bool IncludesArmyStaff(const FMissionPreset& Preset, const FRegimentEraDefinition* Era)
{
    return Era && (!Preset.FigureTarget || Preset.FigureTarget >= MissionFigureCount(Preset, true));
}

std::optional<int32> FortressDefendingTeam(const FMissionPreset& Preset)
{
    if (!battle::MarchHasFortress(Preset.Terrain))
        return {};
    const auto& Era = Preset.Era;
    if (Era.Id == TEXT("ancient") && (Era.BlueFaction == TEXT("greece") || Era.OrangeFaction == TEXT("greece")))
        return Era.BlueFaction == TEXT("greece") ? 0 : 1;
    if (Era.Id == MagicalMedievalEraId &&
        (Preset.HistoricalIdentity == MissionDaykanId || Preset.HistoricalIdentity == MissionThirdOutpostId))
    {
        const auto BesiegingFaction = [](const FString& Faction) { return Faction == TEXT("undead") || Faction == TEXT("orcs"); };
        if (Era.BlueFaction == TEXT("humans") && BesiegingFaction(Era.OrangeFaction))
            return 0;
        if (Era.OrangeFaction == TEXT("humans") && BesiegingFaction(Era.BlueFaction))
            return 1;
    }
    return {};
}

int32 ChronicleFootCommandTeam(const FMissionPreset& Preset)
{
    if (Preset.HistoricalIdentity != MissionSoLeylId && Preset.HistoricalIdentity != MissionDaykanId)
        return INDEX_NONE;
    if (Preset.Era.BlueFaction == TEXT("undead"))
        return 0;
    return Preset.Era.OrangeFaction == TEXT("undead") ? 1 : INDEX_NONE;
}

battle::FormationFootprint FormationSize(battle::FormationSpec Formation, int32 Count)
{
    return battle::Footprint(Formation, uint32(Count));
}
}

battle::Pose MissionIndividualPose(const FMissionPreset& Preset, int32 Team, int32 Slot)
{
    const auto& Entry = Preset.Individuals[Team][Slot];
    const float Side = Team == 0 ? -1.f : 1.f;
    const float Rear = Preset.Field.HalfWidth() * (.67f + .11f * (Slot / 6));
    const float Lateral = (float(Slot % 6) - 2.5f) * FMath::Min(7.f, Preset.Field.HalfHeight() * .24f);
    battle::Pose Pose{{Side * Rear, Lateral, 0.f}, Team == 0 ? 0.f : battle::Pi};
    if (battle::MarchHasFortress(Preset.Terrain))
    {
        const int32 Defender = FortressDefendingTeam(Preset).value_or(Preset.Era.BlueFaction == TEXT("greece") ? 0 : 1);
        const auto Fort = battle::MarchFortressLayout(Preset.Field, Preset.Terrain);
        if (Team == Defender)
        {
            Pose.position = {Fort.center.x - Fort.half_width * .45f,
                Fort.center.y + FMath::Clamp(Lateral, -Fort.half_height * .6f, Fort.half_height * .6f), 0.f};
            Pose.yaw = battle::Pi;
        }
        else
            Pose = {{-Rear, Lateral, 0.f}, 0.f};
    }
    Pose.position.x = Entry.StartX.value_or(Pose.position.x);
    Pose.position.y = Entry.StartY.value_or(Pose.position.y);
    return Pose;
}

int32 MissionFigureCount(const FMissionRoster& Roster, bool bArmyStaff)
{
    const auto Count = CountMissionStrength(Roster, bArmyStaff);
    return Count.Troops + Count.Staff + Count.Platforms;
}

int32 MissionFigureCount(const FMissionPreset& Preset, bool bArmyStaff)
{
    return MissionFigureCount(DeploymentRoster(Preset), bArmyStaff) +
        MissionIndividualCount(Preset, 0) + MissionIndividualCount(Preset, 1);
}

battle::GridNavigationService MakeMissionNavigation(const std::vector<battle::Obstacle>& Obstacles,
    battle::MarchField Field)
{
    const int32 Cell = NavigationSpacing(Field);
    return battle::GridNavigationService(Obstacles, float(Cell),
        uint32(FMath::DivideAndRoundUp(Field.width_m, Cell) + 1),
        uint32(FMath::DivideAndRoundUp(Field.height_m, Cell) + 1),
        {-Field.HalfWidth(), -Field.HalfHeight(), 0.f});
}

TOptional<int32> FindInvalidScaledDeployment(const FMissionPreset& Preset)
{
    const auto* Era = Preset.Era.IsSet() ? RegimentEraCatalog::Find(Preset.Era.Id) : nullptr;
    const auto Roster = ResolveMissionRoster(DeploymentRoster(Preset), RegimentFigureTarget(Preset), IncludesArmyStaff(Preset, Era));
    auto Obstacles = battle::MarchObstacles(Preset.Terrain, Preset.Field);
    RegimentMergon::AppendTerrain(Preset.Id, Obstacles, true);
    for (const auto& Area : Preset.PaintedTerrain)
        if (battle::TerrainBlocksMovement(Area))
            Obstacles.push_back(Area);
    const auto Navigation = MakeMissionNavigation(Obstacles, Preset.Field);
    const bool bLinearInfantry = Preset.bRegimentTactics && Era && Era->Rules.linear_infantry;
    const auto* Blue = Era ? RegimentEraCatalog::FindFaction(*Era, Preset.Era.BlueFaction) : nullptr;
    const auto* Orange = Era ? RegimentEraCatalog::FindFaction(*Era, Preset.Era.OrangeFaction) : nullptr;
    std::vector<FDeployment> Deployed;
    for (int32 Index = 0; Index < MissionRosterCapacity; ++Index)
    {
        const auto& Entry = Roster[Index];
        if (!Entry.bEnabled)
            continue;
        const auto Infantry = MissionInfantry(RegimentEraCatalog::RosterFaction(Era,
            MissionTeam(Index) == 0 ? Blue : Orange, Entry), Entry);
        const auto Size = FormationSize(MissionFormation(Entry, Preset.Terrain, Preset.Field, bLinearInfantry, Infantry),
            TroopCount(Entry) + Entry.CommandStaffCount());
        if (Size.depth_m > Preset.Field.width_m || Size.width_m > Preset.Field.height_m)
            return Index;
        if (!Preset.StartsInBattle())
            continue;

        const auto Start = MissionStartingPosition(Index, Entry, Preset.Field);
        const battle::Pose Anchor{Start, MissionTeam(Index) == 0 ? 0.f : battle::Pi};
        const auto Pose = FindDeployment(Anchor, Size, Navigation, Deployed, Preset.Terrain, Preset.Field);
        if (!Pose)
            return Index;
        Deployed.push_back({*Pose, Size});
    }
    return {};
}

namespace
{
std::vector<battle::MarchRegiment> MakeOpening(const FMissionRoster& Roster, battle::MarchTerrain Terrain,
    battle::MarchField Field, int32 FigureTarget, bool bArmyStaff,
    std::span<const FRegimentMissionInfantry> InfantrySetup)
{
    const auto ResolvedRoster = ResolveMissionRoster(Roster, FigureTarget, bArmyStaff);
    std::vector<battle::MarchRegiment> Regiments;
    Regiments.reserve(MissionRosterExtent(Roster));
    auto Lanes = battle::MarchCrossingsFor(Terrain);
    if (Lanes.empty())
        Lanes = battle::MarchCrossings;

    for (int32 Index = 0; Index < MissionRosterCapacity; ++Index)
    {
        const auto& Entry = Roster[Index];
        if (!Entry.bEnabled)
            continue;
        const auto Start = MissionStartingPosition(Index, Entry, Field);
        const int32 Team = MissionTeam(Index);
        const int32 Rank = Index % MissionDefaultRegimentsPerGroup;
        const auto Lane = std::ranges::min_element(Lanes, {},
            [Start](const auto& Crossing) { return std::abs(Crossing.y - Start.y); });
        const float WaypointX = -17.f + (Team == 0 ? -12.f : 12.f) * Rank;
        Regiments.push_back({
            {uint64(Index + 1)}, Team, {Start, Team == 0 ? 0.f : battle::Pi},
            battle::Vec3{WaypointX, Lane->y, 0.f}});
        const auto Infantry = Index < int32(InfantrySetup.size()) ? InfantrySetup[Index] : FRegimentMissionInfantry{};
        Regiments.back().formation = MissionFormation(ResolvedRoster[Index], Terrain, Field, false, Infantry);
        Regiments.back().figure_count = TroopCount(ResolvedRoster[Index]) + ResolvedRoster[Index].CommandStaffCount();
        Regiments.back().troop = Entry.bCavalry ? battle::UnitTroop::Mounted : battle::UnitTroop::Infantry;
        Regiments.back().fixed_frontage = battle::IsSiegeEngine(Entry.Platform);
        if (Regiments.back().fixed_frontage)
            Regiments.back().posture = battle::MarchPosture::BattleLine;
    }

    // Keep the original staging lanes whenever a pair can make contact. With
    // sparse armies, have one orange regiment approach the nearest blue lane.
    battle::MarchRegiment* Lead = nullptr;
    float StagingY = 0.f;
    float LaneDistance = TNumericLimits<float>::Max();
    std::ranges::stable_sort(Regiments, {}, &battle::MarchRegiment::team);
    const auto Orange = std::ranges::find(Regiments, 1, &battle::MarchRegiment::team);
    for (auto Blue = Regiments.begin(); Blue != Orange; ++Blue)
    for (auto Enemy = Orange; Enemy != Regiments.end(); ++Enemy)
    {
        const float Distance = std::abs(Blue->waypoint->y - Enemy->waypoint->y);
        if (Distance < LaneDistance)
        {
            Lead = &*Enemy;
            StagingY = Blue->waypoint->y;
            LaneDistance = Distance;
        }
    }
    if (Lead)
        Lead->waypoint->y = StagingY;
    return Regiments;
}
}

std::vector<battle::MarchRegiment> MakeMissionOpening(const FMissionRoster& Roster, battle::MarchTerrain Terrain,
    battle::MarchField Field, int32 FigureTarget)
{
    return MakeOpening(Roster, Terrain, Field, FigureTarget, false, {});
}

std::vector<battle::MarchRegiment> MakeMissionOpening(const FMissionPreset& Preset)
{
    const auto* Era = Preset.Era.IsSet() ? RegimentEraCatalog::Find(Preset.Era.Id) : nullptr;
    const auto* Blue = Era ? RegimentEraCatalog::FindFaction(*Era, Preset.Era.BlueFaction) : nullptr;
    const auto* Orange = Era ? RegimentEraCatalog::FindFaction(*Era, Preset.Era.OrangeFaction) : nullptr;
    const auto Roster = DeploymentRoster(Preset);
    auto Opening = MakeOpening(Roster, Preset.Terrain, Preset.Field, RegimentFigureTarget(Preset), IncludesArmyStaff(Preset, Era),
        MissionInfantrySetup(Roster, Era, Blue, Orange));
    if (battle::MarchHasFortress(Preset.Terrain))
    {
        const int32 DefendingTeam = FortressDefendingTeam(Preset).value_or(Preset.Era.BlueFaction == TEXT("greece") ? 0 : 1);
        for (auto& Regiment : Opening)
            Regiment.pose.yaw = Regiment.team == DefendingTeam ? battle::Pi : 0.f;
    }
    if (Preset.Id == MissionFirstEncounterId)
    {
        const auto Center = std::ranges::find(Opening, battle::RegimentId{2}, &battle::MarchRegiment::id);
        if (Center != Opening.end())
            for (auto& Regiment : Opening)
                if (Regiment.team == 1)
                {
                    const auto Direction = Center->pose.position - Regiment.pose.position;
                    Regiment.pose.yaw = std::atan2(Direction.y, Direction.x);
                }
    }
    if (Preset.Objective.Goal == EMissionGoal::HillDefense)
    {
        double SumX[2] = {};
        int32 Counts[2] = {};
        for (const auto& Regiment : Opening)
        {
            SumX[Regiment.team] += Regiment.pose.position.x;
            ++Counts[Regiment.team];
        }
        if (Counts[0] && Counts[1] && SumX[0] / Counts[0] > SumX[1] / Counts[1])
            for (auto& Regiment : Opening)
                Regiment.pose.yaw = Regiment.team == 0 ? battle::Pi : 0.f;
    }
    return Opening;
}

static battle::Scenario BuildMissionBattleWithCircles(const FMissionRoster& Roster,
    std::span<const battle::MarchRegiment> March, battle::MarchTerrain Terrain, EMissionDeployment DeploymentMode,
    bool bRegimentTactics, battle::MarchField Field, int32 FigureTarget, bool bLinearInfantry, bool bArmyStaff,
    std::span<const FRegimentMissionInfantry> InfantrySetup, bool bReverseFacing,
    const FMissionMagicCircles& MagicCircles, int32 FootCommandTeam = INDEX_NONE, int32 GarrisonTeam = INDEX_NONE,
    bool bFantasyDeputies = false, int32 MagicOpeningCrossing = INDEX_NONE, uint8 OrcCommandTeams = 0,
    const FMissionPreset* IndividualPreset = nullptr, const FRegimentEraFaction* const* Factions = nullptr,
    const std::array<const FMissionTimeLoadout*, TeamCount>& TimeLoadouts = {},
    TConstArrayView<battle::Obstacle> PaintedTerrain = {})
{
    namespace Command = battle::command;
    const auto FacesEast = [bReverseFacing](int32 Team) { return (Team == 0) != bReverseFacing; };
    const auto Fortress = GarrisonTeam != INDEX_NONE ? std::optional{battle::MarchFortressLayout(Field, Terrain)} : std::nullopt;
    const auto KeepInCourtyard = [](battle::Pose& Pose, const battle::MarchFortress& Fort, float Margin)
    {
        const float HalfWidth = FMath::Max(0.f, Fort.half_width - Margin);
        const float HalfHeight = FMath::Max(0.f, Fort.half_height - Margin);
        Pose.position.x = FMath::Clamp(Pose.position.x, Fort.center.x - HalfWidth, Fort.center.x + HalfWidth);
        Pose.position.y = FMath::Clamp(Pose.position.y, Fort.center.y - HalfHeight, Fort.center.y + HalfHeight);
    };
    const int32 RegimentSlots = MissionRosterExtent(Roster);
    std::array<bool, GroupCount> ActiveGroups{};
    if (bFantasyDeputies)
        for (const auto& Company : March)
            if (Company.id.value >= 1 && Company.id.value <= uint64(RegimentSlots))
            {
                const int32 Index = int32(Company.id.value - 1);
                if (Roster[Index].bEnabled && !Roster[Index].IsSoloFigure() && !Roster[Index].IsTrollCompany() &&
                    Company.team == MissionTeam(Index))
                    ActiveGroups[Company.team * MissionGroupsPerTeam + MissionGroup(Index, Roster[Index]) - 1] = true;
            }
    const int32 DeputyCount = int32(std::ranges::count(ActiveGroups, true));
    const auto ResolvedRoster = ResolveMissionRoster(Roster, FMath::Max(0, FigureTarget - DeputyCount), bArmyStaff);
    uint64 UnitIdStride = MinimumUnitIdStride;
    for (const auto& Entry : ResolvedRoster)
        if (Entry.bEnabled)
            UnitIdStride = FMath::Max(UnitIdStride, uint64(TroopCount(Entry) + MissionCommandStaffCount + 1));

    battle::Scenario Scenario;
    if (FigureTarget > 0)
        Scenario.units.reserve(FigureTarget);
    Scenario.rules.local_melee = true;
    Scenario.rules.regiment_tactics = bRegimentTactics;
    Scenario.rules.mixed_rank_tactics = bRegimentTactics;
    Scenario.rules.sustained_melee = bRegimentTactics;
    Scenario.rules.formed_fire_on_skirmishers = true;
    Scenario.rules.close_ranged_casualty_gaps = Scenario.rules.regiment_tactics;
    Scenario.rules.meeting_engagement = bRegimentTactics;
    Scenario.rules.individual_rout = bRegimentTactics;
    Scenario.rules.controlled_arrow_aim = true;
    Scenario.obstacles = battle::MarchTerrainAreas(Terrain, Field);
    if (IndividualPreset)
        RegimentMergon::AppendTerrain(IndividualPreset->Id, Scenario.obstacles);
    // The full-width pavement carries whole formations abreast. Narrow bridge traffic rules
    // reserve a crossing for a single regiment, which would let its garrison seal the deck.
    if (Terrain == battle::MarchTerrain::SinenaBridge)
        for (auto& Area : Scenario.obstacles)
            if (Area.feature == battle::TerrainFeature::Bridge)
                Area.feature = battle::TerrainFeature::Road;
    for (const auto& Area : PaintedTerrain)
        Scenario.obstacles.push_back(Area);
    Scenario.hill = battle::MarchHill(Terrain, Field);
    Scenario.field_bounds = battle::TerrainFieldBounds{Field.HalfWidth(), Field.HalfHeight()};
    auto& Setup = Scenario.command_setup.emplace();
    const auto Navigation = MakeMissionNavigation(Scenario.obstacles, Field);
    std::vector<FDeployment> Deployed;
    std::array<bool, GroupCount> GroupHasCavalry{};
    std::array<std::optional<battle::Pose>, TeamCount> ArmyRear{};
    std::array<std::optional<battle::Pose>, TeamCount> CenterSupport{};
    std::array<const battle::MarchRegiment*, MissionRosterCapacity> ById{};
    for (const auto& Regiment : March)
    {
        if (Regiment.id.value < 1 || Regiment.id.value > uint64(RegimentSlots))
            continue;
        const int32 Index = int32(Regiment.id.value - 1);
        if (Roster[Index].bEnabled && Regiment.team == MissionTeam(Index))
            ById[Index] = &Regiment;
    }

    for (int32 Index = 0; Index < RegimentSlots; ++Index)
    {
        const auto* Company = ById[Index];
        if (!Company)
            continue;
        const auto& Entry = ResolvedRoster[Index];
        const int32 StaffCount = Entry.CommandStaffCount();
        const bool bChariot = Entry.Platform == battle::BattlePlatform::ScythedChariot;
        const bool bHasStandard = StaffCount == MissionCommandStaffCount;
        const int32 Count = TroopCount(Entry) + StaffCount;
        const bool bMountedRegiment = Entry.bCavalry;
        const int32 GroupIndex = Company->team * MissionGroupsPerTeam + MissionGroup(Index, Entry) - 1;
        GroupHasCavalry[GroupIndex] |= bMountedRegiment;
        const int32 StaffStart = Entry.Mounted + Entry.Spearmen + Entry.Swords + Entry.PlatformCount;
        auto Anchor = Company->pose;
        if (Entry.ArrivalSeconds > 0 && DeploymentMode == EMissionDeployment::AuthoredStart &&
            !(IndividualPreset && RegimentMergon::IsHiddenAmbushArrival(
                IndividualPreset->Id, Company->team, Entry.ArrivalSeconds)))
            Anchor.yaw = Anchor.position.x >= 0.f ? battle::Pi : 0.f;
        if (DeploymentMode == EMissionDeployment::MarchContact)
        {
            if (const auto* Enemy = ClosestEnemy(*Company, ById))
            {
                const auto Direction = Enemy->pose.position - Anchor.position;
                Anchor.yaw = std::atan2(Direction.y, Direction.x);
            }
            // Match the tactical grid so a first path does not snap into a neighbor.
            Anchor.position.x = SnapToNavigationCell(Anchor.position.x, Field.width_m, NavigationSpacing(Field));
            Anchor.position.y = SnapToNavigationCell(Anchor.position.y, Field.height_m, NavigationSpacing(Field));
        }
        battle::RegimentSpec Regiment;
        Regiment.id = Company->id;
        Regiment.team = Company->team;
        Regiment.name = TCHAR_TO_UTF8(*FString::Printf(TEXT("%s %d%s"),
            Company->team == 0 ? TEXT("Синий") : TEXT("Оранжевый"),
            MissionTeamSlot(Index) + 1, bMountedRegiment ? TEXT(" · конный") : TEXT("")));
        const auto Infantry = Index < int32(InfantrySetup.size()) ? InfantrySetup[Index] : FRegimentMissionInfantry{};
        Regiment.loose_skirmish = Infantry.bLooseOrder;
        Regiment.center_command_ranks = bFantasyDeputies;
        Regiment.flight_capable = Entry.IsDragon() || (Infantry.Mounted &&
            (Infantry.Mounted->ArchetypeId == TEXT("elf_cavalry") ||
             Infantry.Mounted->ArchetypeId == TEXT("elf_mounted_archers")));
        Regiment.autonomous_single_figure = Entry.IsSoloFigure();
        Regiment.disallow_temporary_command = Entry.HasZombieNecromancer() || Regiment.autonomous_single_figure || bChariot;
        if (Entry.InfantryProfile == TEXT("fire_dragon"))
            Regiment.initial_morale = .9f;
        Regiment.formation = MissionFormation(Entry, Terrain, Field, bLinearInfantry, Infantry);
        const auto Size = FormationSize(Regiment.formation, Count);
        auto DeploymentSize = Size;
        if (bRegimentTactics && DeploymentMode == EMissionDeployment::MarchContact &&
            !battle::IsSiegeEngine(Entry.Platform))
        {
            Regiment.deployment_ticks = battle::Tick(FMath::CeilToInt(
                Company->DeploymentSeconds() * FRegimentBattlePlayback::StepsPerSecond));
            Regiment.initial_fatigue = Company->fatigue;
            if (Regiment.deployment_ticks > 0)
            {
                const auto ColumnSize = FormationSize(battle::TravelColumnFormation(Regiment.formation), Count);
                DeploymentSize = {FMath::Max(Size.width_m, ColumnSize.width_m),
                                  FMath::Max(Size.depth_m, ColumnSize.depth_m)};
            }
        }
        const auto* OuterCurtain = Fortress && Fortress->castle_town && Regiment.team == GarrisonTeam && Entry.ArrivalSeconds == 0
            ? &*Fortress : nullptr;
        auto Station = FindDeployment(Anchor, DeploymentSize, Navigation, Deployed, Terrain, Field, nullptr, OuterCurtain);
        if (!Station && OuterCurtain)
            Station = FindDeployment(Anchor, DeploymentSize, Navigation, {}, Terrain, Field, nullptr, OuterCurtain);
        Regiment.pose = Station.value_or(Anchor);
        Regiment.rally_point = Terrain == battle::MarchTerrain::EasternDaykan && Regiment.team != GarrisonTeam
            ? Regiment.pose.position : RallyStation(Index, Regiment.team, Size, Field);
        Regiment.speed = bMountedRegiment ? 5.2f : 3.f;
        const int32 ScreenCandidates = Infantry.bLooseOrder || Infantry.bAvalanche ? 0
            : Infantry.Profile ? (Infantry.Profile->bDetachesSkirmishers ? Count - StaffCount : 0)
                               : Entry.Archers;
        Regiment.skirmisher_count = uint32(FMath::Min(3, ScreenCandidates / 2));
        Scenario.regiments.push_back(Regiment);
        Deployed.push_back({Regiment.pose, DeploymentSize});

        const uint64 Base = uint64(Index) * UnitIdStride;
        for (int32 Slot = 0; Slot < Count; ++Slot)
        {
            battle::UnitSpec Unit;
            Unit.id = {Base + uint64(Slot) + 1};
            Unit.regiment = Regiment.id;
            Unit.pose = Regiment.pose;
            const bool bMounted = bMountedRegiment;
            const bool bSpearman = Slot < Entry.Spearmen;
            Unit.troop = bMounted ? battle::UnitTroop::Mounted
                       : bSpearman ? battle::UnitTroop::Spearman : battle::UnitTroop::Infantry;
            Unit.health = bMounted ? 24.f : 18.f;
            Unit.speed = bMounted ? 6.4f : 4.f;
            Unit.archer = Slot >= StaffStart + StaffCount;
            Unit.weapon.damage = Unit.archer ? 2.f : bMounted ? 3.4f : bSpearman ? 2.8f : 3.f;
            Unit.weapon.range = Unit.archer ? 16.f : bSpearman ? 2.65f : bMounted ? 2.15f : 1.65f;
            if (bSpearman)
            {
                Unit.weapon.windup_ticks = 4;
                Unit.weapon.cooldown_ticks = 22;
            }
            Scenario.units.push_back(Unit);
        }

        if (!StaffCount && !bChariot)
            continue;
        const uint64 StaffId = uint64(Index * MissionCommandStaffCount + 1);
        const Command::NodeId LeafId{Regiment.id.value};
        if (StaffCount)
        {
            auto& Commander = Scenario.officers.emplace_back(battle::OfficerSpec{
                {StaffId}, {Base + uint64(StaffStart + 1)}, 2, 1.f, .7f, .6f, 12.f});
            if (Entry.HasZombieNecromancer())
                Commander.magic_school = battle::MagicSchool::Grave;
            Setup.hierarchy.officers.push_back(CommanderProfile({StaffId}));
        }
        if (bHasStandard)
        {
            Scenario.officers.push_back({{StaffId + 1}, {Base + uint64(StaffStart + 2)}, 3, 1.f, 0.f, 0.f, 12.f});
            Setup.hierarchy.support.push_back({{StaffId + 1}, LeafId, Command::SupportDuty::StandardBearer});
        }
        if (StaffCount > 1)
        {
            Scenario.officers.push_back({{StaffId + 2}, {Base + uint64(StaffStart + StaffCount)}, 4, 0.f, 0.f, 1.f, 12.f});
            Setup.hierarchy.support.push_back({{StaffId + 2}, LeafId, Command::SupportDuty::Musician});
        }
        Command::CommandNode Leaf;
        Leaf.id = LeafId;
        Leaf.parent = {uint64(RegimentSlots + GroupIndex + 1)};
        Leaf.level = Command::Level::Regiment;
        Leaf.team = Regiment.team;
        Leaf.name = Regiment.name;
        if (StaffCount)
            Leaf.commander = {StaffId};
        Leaf.regiment = Regiment.id;
        Setup.hierarchy.nodes.push_back(std::move(Leaf));
    }

    for (int32 GroupIndex = 0; GroupIndex < GroupCount; ++GroupIndex)
    {
        Command::CommandNode Group;
        Group.id = {uint64(RegimentSlots + GroupIndex + 1)};
        Group.level = Command::Level::Group;
        std::optional<battle::Pose> Rear;
        std::optional<battle::Pose> ReinforcementRear;
        float GroupCenterY = 0.f;
        int32 GroupRegimentCount = 0;
        for (const auto& Leaf : Setup.hierarchy.nodes)
        {
            if (Leaf.parent != Group.id)
                continue;
            Group.children.push_back(Leaf.id);
            Group.team = Leaf.team;
            const auto Regiment = std::find_if(Scenario.regiments.begin(), Scenario.regiments.end(),
                [&](const auto& Candidate) { return Candidate.id == Leaf.regiment; });
            const auto& Deployment = Deployed[Regiment - Scenario.regiments.begin()];
            GroupCenterY += Regiment->pose.position.y;
            ++GroupRegimentCount;
            auto Position = Regiment->pose;
            const bool bWaiting = Roster[int32(Leaf.regiment.value - 1)].ArrivalSeconds > 0;
            if (!bWaiting)
                Position.yaw = FacesEast(Group.team) ? 0.f : battle::Pi;
            Position.position = Position.position -
                battle::Forward(Position.yaw) * (Deployment.Size.depth_m * .5f + 3.f);
            auto& Station = bWaiting ? ReinforcementRear : Rear;
            const bool bEast = battle::Forward(Position.yaw).x > 0.f;
            if (!Station || (bEast ? Position.position.x < Station->position.x
                                   : Position.position.x > Station->position.x))
                Station = Position;
        }
        const bool bWaitingGroup = !Rear && ReinforcementRear.has_value();
        if (bWaitingGroup)
            Rear = ReinforcementRear;
        if (!Rear)
            continue;
        if (bFantasyDeputies)
            Rear->position.y = GroupCenterY / GroupRegimentCount;

        Group.parent = ArmyId(Group.team, RegimentSlots);
        const int32 Lane = GroupIndex % MissionGroupsPerTeam;
        const int32 Wing = FacesEast(Group.team) ? Lane : MissionGroupsPerTeam - Lane - 1;
        constexpr std::array Roles = {Command::SectorRole::LeftFlank, Command::SectorRole::Center,
            Command::SectorRole::RightFlank};
        const TCHAR* const Names[] = {TEXT("Левый фланг"), TEXT("Центр"), TEXT("Правый фланг")};
        Group.sector_role = Roles[Wing];
        Group.name = TCHAR_TO_UTF8(Names[Wing]);
        Group.commander = {uint64(RegimentSlots * MissionCommandStaffCount + GroupIndex + 1)};

        battle::UnitSpec Commander;
        const bool bBansrotCommander = Factions && IsBansrot(Factions[Group.team]);
        const bool bMountedCommander = GroupHasCavalry[GroupIndex] && Group.team != FootCommandTeam && !bBansrotCommander;
        Commander.id = {RegimentSlots * UnitIdStride + uint64(GroupIndex + 1)};
        Commander.independent_team = Group.team;
        const battle::FormationFootprint CommanderSize = bMountedCommander
            ? battle::FormationFootprint{.75f, 1.65f} : battle::FormationFootprint{.6f, .6f};
        Rear->position.x = FMath::Clamp(Rear->position.x, -Field.HalfWidth() + 1.f, Field.HalfWidth() - 1.f);
        const bool bOuterGarrison = Terrain == battle::MarchTerrain::EasternDaykan && Group.team == GarrisonTeam && Lane == 0;
        const auto* Courtyard = Fortress && Group.team == GarrisonTeam && !bWaitingGroup && !bOuterGarrison
            ? &*Fortress : nullptr;
        if (Courtyard)
            KeepInCourtyard(*Rear, *Courtyard, 2.f);
        Commander.pose = FindDeployment(*Rear, CommanderSize, Navigation, Deployed, Terrain, Field, Courtyard).value_or(*Rear);
        auto& Rearmost = ArmyRear[Group.team];
        if (!bWaitingGroup && (!Rearmost || (FacesEast(Group.team) ? Commander.pose.position.x < Rearmost->position.x
                                         : Commander.pose.position.x > Rearmost->position.x)))
            Rearmost = Commander.pose;
        Commander.troop = bMountedCommander ? battle::UnitTroop::Mounted : battle::UnitTroop::Infantry;
        Commander.health = 22.f;
        Commander.speed = bMountedCommander ? 6.4f : 4.3f;
        Commander.weapon.damage = 3.f;
        if (bBansrotCommander)
            battle::ApplyBansrotTraits(Commander, battle::BansrotProfile::Sword);
        Scenario.units.push_back(Commander);
        Deployed.push_back({Commander.pose, CommanderSize});
        Scenario.officers.push_back({Group.commander, Commander.id, 1, .8f, .85f, .8f, 15.f});
        auto Profile = CommanderProfile(Group.commander);
        Profile.command_capacity = uint32(Group.children.size());
        Setup.hierarchy.officers.push_back(Profile);
        if (bFantasyDeputies)
        {
            constexpr uint64 FirstDeputyOffset = GroupCount + TeamCount + TeamCount * ArmyStaffCount + TeamCount * CircleMageCount + 1;
            const uint64 Offset = FirstDeputyOffset + GroupIndex;
            const battle::OfficerId DeputyId{uint64(RegimentSlots * MissionCommandStaffCount) + Offset};
            auto Deputy = Commander;
            Deputy.id = {RegimentSlots * UnitIdStride + Offset};
            Deputy.name = TCHAR_TO_UTF8(*NSLOCTEXT("RegimentMission", "FantasyLieutenant", "Лейтенант").ToString());
            auto Station = Commander.pose;
            Station.position = Station.position - battle::Forward(Station.yaw) * 1.8f;
            if (Courtyard)
                KeepInCourtyard(Station, *Courtyard, 2.f);
            Deputy.pose = FindDeployment(Station, CommanderSize, Navigation, Deployed, Terrain, Field, Courtyard).value_or(Station);
            Scenario.units.push_back(Deputy);
            Deployed.push_back({Deputy.pose, CommanderSize});
            Scenario.officers.push_back({DeputyId, Deputy.id, 1, .6f, .65f, .6f, 15.f});
            auto DeputyProfile = CommanderProfile(DeputyId);
            DeputyProfile.command_capacity = Profile.command_capacity;
            Setup.hierarchy.officers.push_back(DeputyProfile);
            Group.succession.push_back(DeputyId);
        }
        if (!bWaitingGroup && Group.sector_role == Command::SectorRole::Center)
            CenterSupport[Group.team] = Commander.pose;
        Setup.hierarchy.nodes.push_back(std::move(Group));
    }

    for (int32 Team = 0; Team < TeamCount; ++Team)
    {
        if (!ArmyRear[Team])
            continue;
        Command::CommandNode Army;
        Army.id = ArmyId(Team, RegimentSlots);
        Army.level = Command::Level::Army;
        Army.team = Team;
        const TCHAR* ArmyName = Team == 0 ? TEXT("Генерал синих") : TEXT("Генерал оранжевых");
        Army.name = TCHAR_TO_UTF8(ArmyName);
        Army.commander = {uint64(RegimentSlots * MissionCommandStaffCount + GroupCount + Team + 1)};
        const battle::MarchRegiment* Lead = nullptr;
        for (const auto& Group : Setup.hierarchy.nodes)
            if (Group.parent == Army.id)
            {
                Army.children.push_back(Group.id);
                const auto Front = std::ranges::find_if(Group.children, [&](const auto Id)
                {
                    return Roster[int32(Id.value - 1)].ArrivalSeconds == 0;
                });
                if (Front != Group.children.end() && (!Lead || Group.sector_role == Command::SectorRole::Center))
                    Lead = ById[Front->value - 1];
            }

        battle::UnitSpec General;
        const bool bOrcGeneral = (OrcCommandTeams & (1u << Team)) != 0;
        const bool bBansrotGeneral = Factions && IsBansrot(Factions[Team]);
        const bool bMountedGeneral = Team != FootCommandTeam && !bOrcGeneral && !bBansrotGeneral;
        General.id = {RegimentSlots * UnitIdStride + uint64(GroupCount + Team + 1)};
        General.independent_team = Team;
        General.troop = bMountedGeneral ? battle::UnitTroop::Mounted : battle::UnitTroop::Infantry;
        General.health = 26.f;
        General.speed = bMountedGeneral ? 6.4f : 4.3f;
        General.weapon.damage = 3.f;
        if (bOrcGeneral)
        {
            General.name = TCHAR_TO_UTF8(*NSLOCTEXT("RegimentMission", "OrcChief", "Орочий вождь").ToString());
            General.orc = General.orc_chief = true;
            General.health = 36.f;
            General.armour = .85f;
            General.weapon.damage = 5.2f;
            General.weapon.range = 2.15f;
            General.d20 = battle::D20Profile{6, 16, 12};
        }
        if (bBansrotGeneral)
            battle::ApplyBansrotTraits(General, battle::BansrotProfile::Sword);
        auto Rear = *ArmyRear[Team];
        const float Direction = FacesEast(Team) ? 1.f : -1.f;
        Rear.yaw = FacesEast(Team) ? 0.f : battle::Pi;
        Rear.position.x = -Direction * std::clamp(-Direction * Rear.position.x + 6.f,
            battle::MarchCrossingBankX(Terrain) + 2.f, Field.HalfWidth() - 2.f);
        Rear.position.y = 0.f;
        const battle::FormationFootprint GeneralSize = bMountedGeneral
            ? battle::FormationFootprint{.75f, 1.65f} : battle::FormationFootprint{.6f, .6f};
        const auto* Courtyard = Fortress && Team == GarrisonTeam ? &*Fortress : nullptr;
        if (Courtyard)
            KeepInCourtyard(Rear, *Courtyard, 7.f);
        General.pose = FindDeployment(Rear, GeneralSize, Navigation, Deployed, Terrain, Field, Courtyard).value_or(Rear);
        Scenario.units.push_back(General);
        Deployed.push_back({General.pose, GeneralSize});
        Scenario.officers.push_back({Army.commander, General.id, 1, .8f, .9f, .8f, 18.f});
        auto Profile = CommanderProfile(Army.commander);
        Profile.command_capacity = uint32(Army.children.size());
        Profile.command_radius_m = 90.f;
        Setup.hierarchy.officers.push_back(Profile);

        // The independent army support roles use mounted figures.
        if (bArmyStaff && bMountedGeneral)
            for (int32 Index = 0; Index < ArmyStaffCount; ++Index)
            {
                const bool bBodyguard = Index < ArmyBodyguards;
                const bool bStandard = Index == ArmyStaffCount - 1;
                const auto Duty = bBodyguard ? Command::SupportDuty::Bodyguard :
                    bStandard ? Command::SupportDuty::StandardBearer : Command::SupportDuty::Adjutant;
                const int32 DutyIndex = bBodyguard ? Index : Index - ArmyBodyguards;
                const uint64 Offset = uint64(GroupCount + TeamCount + Team * ArmyStaffCount + Index + 1);
                const battle::OfficerId StaffOfficer{RegimentSlots * MissionCommandStaffCount + Offset};
                auto Staff = General;
                Staff.id = {RegimentSlots * UnitIdStride + Offset};
                Staff.name = TCHAR_TO_UTF8(bBodyguard ? TEXT("Телохранитель") :
                    bStandard ? TEXT("Штабной знаменосец") : TEXT("Адъютант"));
                Staff.health = bBodyguard ? 18.f : 14.f;
                Staff.speed = bBodyguard || bStandard ? 7.2f : 8.5f;
                Staff.weapon.damage = bBodyguard ? 2.f : 0.f;
                auto Station = Command::ArmyStaffStation(General.pose, Duty, bStandard ? 0u : size_t(DutyIndex));
                if (Courtyard)
                    KeepInCourtyard(Station, *Courtyard, 2.f);
                Staff.pose = FindDeployment(Station, GeneralSize, Navigation, Deployed, Terrain, Field, Courtyard).value_or(Station);
                Scenario.units.push_back(Staff);
                Deployed.push_back({Staff.pose, GeneralSize});
                Scenario.officers.push_back({StaffOfficer, Staff.id, Command::ArmyStaffOfficerRole});
                Setup.hierarchy.support.push_back({StaffOfficer, Army.id, Duty});
            }

        if (const auto* Loadout = TimeLoadouts[Team])
        {
            constexpr battle::FormationFootprint SorceressSize{1.f, 1.f};
            auto Station = CenterSupport[Team].value_or(General.pose);
            Station.position = Station.position - battle::Forward(Station.yaw) * 2.8f;
            if (Courtyard)
                KeepInCourtyard(Station, *Courtyard, 2.f);
            const auto Ground = FindDeployment(Station, SorceressSize, Navigation, Deployed, Terrain, Field, Courtyard);
            // The sorceress uses the first reserved mage slot on an elven side.
            const uint64 Offset = GroupCount + TeamCount + TeamCount * ArmyStaffCount + Team * CircleMageCount + 1;
            battle::UnitSpec Sorceress;
            Sorceress.id = {RegimentSlots * UnitIdStride + Offset};
            Sorceress.independent_team = Team;
            Sorceress.pose = Ground.value_or(General.pose);
            Sorceress.pose.position.z = Loadout->bSkiff ? battle::FlightHeight(battle::FlightAltitude::Low) : 0.f;
            Sorceress.name = TCHAR_TO_UTF8(*NSLOCTEXT("RegimentMission", "ElvenTimeSorceress", "Эльфийская волшебница").ToString());
            Sorceress.health = 22.f;
            Sorceress.speed = Loadout->bSkiff ? 16.f : 6.f;
            Sorceress.weapon.damage = 0.f;
            Sorceress.d20 = battle::D20Profile{8, 6, 14};
            Sorceress.time_skiff = Loadout->bSkiff;
            Deployed.push_back({Sorceress.pose, SorceressSize});

            battle::OfficerSpec Officer;
            Officer.id = {uint64(RegimentSlots * MissionCommandStaffCount) + Offset};
            Officer.unit = Sorceress.id;
            Officer.magic_school = battle::MagicSchool::Time;
            Officer.time_mana_crystals = uint8(FMath::Clamp(Loadout->Crystals, 0, FMissionTimeLoadout::MaxCrystals));
            Officer.time_ring = Loadout->Ring;
            Scenario.units.push_back(std::move(Sorceress));
            Scenario.officers.push_back(Officer);
        }

        const auto Schools = MagicCircles[Team];
        if (!Schools.IsEmpty())
        {
            constexpr float BaseCircleRadius = 1.6f;
            constexpr float MageWidth = .6f;
            constexpr float CircleWidth = 2.f * BaseCircleRadius + MageWidth;
            constexpr float FieldInset = 2.2f;
            constexpr battle::FormationFootprint CircleSize{CircleWidth, CircleWidth};
            const bool bCastingTower = Courtyard && Courtyard->castle_town && Schools.Num() == CircleMageCount;
            const float CircleRadius = bCastingTower ? BaseCircleRadius * Courtyard->wall_half_thickness / .8f : BaseCircleRadius;
            auto Station = !Courtyard && CenterSupport[Team] ? *CenterSupport[Team] : General.pose;
            Station.position = Station.position - battle::Forward(Station.yaw) * 2.8f;
            const auto Crossings = battle::MarchCrossingsFor(Terrain);
            if (MagicOpeningCrossing >= 0 && size_t(MagicOpeningCrossing) < Crossings.size())
            {
                // The bridge detail starts within casting range, behind its own riverbank.
                Station.yaw = FacesEast(Team) ? 0.f : battle::Pi;
                Station.position.x = FacesEast(Team) ? -12.f : 12.f;
                Station.position.y = Crossings[MagicOpeningCrossing].y;
            }
            Station.position.x = FMath::Clamp(Station.position.x, -Field.HalfWidth() + FieldInset, Field.HalfWidth() - FieldInset);
            Station.position.y = FMath::Clamp(Station.position.y, -Field.HalfHeight() + FieldInset, Field.HalfHeight() - FieldInset);
            if (Courtyard)
                KeepInCourtyard(Station, *Courtyard, FieldInset);
            const auto Circle = bCastingTower ? std::optional{DaykanCastingPose(*Courtyard)}
                : FindDeployment(Station, CircleSize, Navigation, Deployed, Terrain, Field, Courtyard);
            if (Circle)
            {
                if (!bCastingTower)
                    Deployed.push_back({*Circle, CircleSize});
                for (int32 Index = 0; Index < CircleMageCount; ++Index)
                {
                    const uint64 Offset = GroupCount + TeamCount + TeamCount * ArmyStaffCount +
                        Team * CircleMageCount + Index + 1;
                    const auto School = Schools[Schools.Num() == 1 ? 0 : Index];
                    battle::UnitSpec Mage;
                    Mage.id = {RegimentSlots * UnitIdStride + Offset};
                    Mage.independent_team = Team;
                    Mage.pose = *Circle;
                    const float Angle = Circle->yaw + Index * (2.f * battle::Pi / CircleMageCount);
                    Mage.pose.position = Mage.pose.position + battle::Forward(Angle) * CircleRadius;
                    Mage.pose.yaw = Angle + battle::Pi;
                    Mage.name = TCHAR_TO_UTF8(*CircleMageName(School, Index).ToString());
                    Mage.health = 22.f;
                    Mage.speed = 4.3f;
                    Mage.weapon.damage = 3.f;
                    Mage.weapon.range = 1.65f;

                    battle::OfficerSpec Officer;
                    Officer.id = {uint64(RegimentSlots * MissionCommandStaffCount) + Offset};
                    Officer.unit = Mage.id;
                    Officer.magic_school = School;
                    Officer.magic_circle = true;
                    Scenario.units.push_back(std::move(Mage));
                    Scenario.officers.push_back(Officer);
                }
            }
        }

        if (const auto* Enemy = Lead ? ClosestEnemy(*Lead, ById) : nullptr)
        {
            Command::CommandTask Task;
            Task.id = {uint64(Team + 1)};
            Task.recipient = Army.id;
            Task.action = Command::TaskKind::Attack;
            Task.intent.target_regiment = Enemy->id;
            Task.intent.objective_position = Enemy->pose.position;
            Task.authority.initiative = Command::InitiativePolicy::WithinIntent;
            Task.authority.may_change_target = true;
            Task.authority.may_pursue = true;
            Task.authority.pursuit_limit_m = 30.f;
            Task.status = Command::TaskStatus::Active;
            Setup.missions.push_back(Task);
        }
        Setup.hierarchy.nodes.push_back(std::move(Army));
    }
    if (IndividualPreset)
        for (int32 Team = 0; Team < TeamCount; ++Team)
            for (int32 Slot = 0; Slot < MissionIndividualSlots; ++Slot)
            {
                const auto& Entry = IndividualPreset->Individuals[Team][Slot];
                if (Entry.Kind == EMissionIndividualKind::None)
                    continue;
                const auto* Profile = MissionIndividualProfile(Entry.Kind);
                const auto& Faction = *Factions[Team];
                if (!Profile || !MissionCanRecruit(Faction, *Profile))
                    return {};
                auto Anchor = MissionIndividualPose(*IndividualPreset, Team, Slot);
                Anchor.yaw = FacesEast(Team) ? 0.f : battle::Pi;
                const auto Size = MissionIndividualFootprint(Entry.Kind);
                const auto* Courtyard = Fortress && Team == GarrisonTeam &&
                    !Entry.StartX && !Entry.StartY ? &*Fortress : nullptr;
                const auto Pose = FindDeployment(Anchor, Size, Navigation, Deployed, Terrain, Field, Courtyard);
                if (!Pose)
                    return {};

                battle::UnitSpec Unit;
                Unit.id = MissionIndividualId(Team, Slot);
                Unit.independent_team = Team;
                Unit.pose = *Pose;
                Unit.name = TCHAR_TO_UTF8(*Profile->Name.ToString());
                if (Entry.Kind == EMissionIndividualKind::BansrotMarshal)
                    battle::ApplyBansrotTraits(Unit, battle::BansrotProfile::Marshal);
                else if (Profile->School == battle::MagicSchool::None)
                {
                    const bool bTroll = Entry.Kind == EMissionIndividualKind::Troll;
                    if (bTroll)
                        Unit.monster_kind = battle::MonsterKind::Troll;
                    const auto& Troop = bTroll ? Faction.InfantryProfiles.FindChecked(TEXT("orc_trolls")).Troop
                        : Faction.Troops[int32(ERegimentEraRole::Swords)];
                    Unit.health = Entry.Kind == EMissionIndividualKind::Hero ? FMath::Max(26.f, Troop.Health) : Troop.Health;
                    Unit.speed = Troop.Speed;
                    Unit.armour = Troop.Armour;
                    Unit.weapon = Troop.Weapon;
                    Unit.d20 = Troop.D20;
                }
                else
                {
                    // Same individual profile as the existing circle casters.
                    Unit.health = 22.f;
                    Unit.speed = 4.3f;
                    Unit.weapon.damage = 3.f;
                    Unit.weapon.range = 1.65f;
                }
                if (Unit.monster_kind != battle::MonsterKind::Troll)
                {
                    battle::OfficerSpec Officer;
                    Officer.id = {Unit.id.value};
                    Officer.unit = Unit.id;
                    Officer.magic_school = Profile->School;
                    Officer.simplification_medallion = Entry.bMedallion;
                    Scenario.officers.push_back(Officer);
                }
                Scenario.units.push_back(std::move(Unit));
                Deployed.push_back({*Pose, Size});
            }
    return Scenario;
}

battle::Scenario BuildMissionBattle(const FMissionRoster& Roster, std::span<const battle::MarchRegiment> March,
    battle::MarchTerrain Terrain, EMissionDeployment DeploymentMode, bool bRegimentTactics, battle::MarchField Field,
    int32 FigureTarget, bool bLinearInfantry, bool bArmyStaff,
    std::span<const FRegimentMissionInfantry> InfantrySetup, bool bReverseFacing)
{
    return BuildMissionBattleWithCircles(Roster, March, Terrain, DeploymentMode, bRegimentTactics, Field, FigureTarget,
        bLinearInfantry, bArmyStaff, InfantrySetup, bReverseFacing, {});
}

namespace
{
#include "RegimentMissionSinena.inl"

void PrepareFortress(battle::Scenario& Scenario, const FMissionPreset& Preset,
    const FRegimentEraFaction& Defenders, int32 DefendingTeam)
{
    auto& Fortress = Scenario.fortress.emplace(battle::MarchFortressLayout(Preset.Field, Preset.Terrain));
    const bool bPalaepaphos = Preset.Terrain == battle::MarchTerrain::Palaepaphos;
    const bool bDaykan = Fortress.castle_town;
    const bool bBansrotDefenders = IsBansrot(&Defenders);
    Fortress.defending_team = DefendingTeam;
    Scenario.siege_segments = battle::MarchFortressSegments(Fortress);
    struct FWallFace
    {
        FText Name;
        float Yaw;
    };
    const FWallFace Sides[] = {
        {NSLOCTEXT("RegimentMission", "FortressSouthPost", "Южная стена"), -.5f * battle::Pi},
        {NSLOCTEXT("RegimentMission", "FortressNorthPost", "Северная стена"), .5f * battle::Pi},
        {NSLOCTEXT("RegimentMission", "FortressWestPost", "Западная стена"), battle::Pi},
        {NSLOCTEXT("RegimentMission", "FortressEastPost", "Восточная стена"), 0.f}
    };
    uint64 NextUnit = 1;
    for (const auto& Unit : Scenario.units)
        NextUnit = FMath::Max(NextUnit, Unit.id.value + 1);
    uint64 NextPost = Preset.Era.Id == MagicalMedievalEraId ? FirstFortressPostRegimentId : MissionRosterCapacity + 1;

    // Keep the original men, profiles and figure budget. Officers and the remaining reserve stay with their regiment.
    struct FPostReserves
    {
        std::vector<std::size_t> Bowmen, Infantry;
    };
    std::array<FPostReserves, MissionGroupsPerTeam> Reserves;
    if (bDaykan || Fortress.terraced_keep)
    {
        TSet<uint64> Staff;
        for (const auto& Officer : Scenario.officers)
            Staff.Add(Officer.unit.value);
        for (std::size_t Index = Scenario.units.size(); Index-- > 0;)
        {
            const auto& Unit = Scenario.units[Index];
            if (!Unit.regiment || Unit.regiment.value > MissionRosterCapacity ||
                Unit.monster_kind != battle::MonsterKind::None || Unit.troop == battle::UnitTroop::Mounted ||
                Unit.platform != battle::BattlePlatform::None ||
                Staff.Contains(Unit.id.value))
                continue;
            const int32 Slot = int32(Unit.regiment.value - 1);
            const auto& Entry = Preset.Roster[Slot];
            if (MissionTeam(Slot) != DefendingTeam || Entry.ArrivalSeconds != 0)
                continue;
            auto& Reserve = Reserves[MissionGroup(Slot, Entry) - 1];
            (Unit.archer ? Reserve.Bowmen : Reserve.Infantry).push_back(Index);
        }
    }
    const auto AddPost = [&](FText Name, battle::Pose Pose, int32 Count, float StationSpacing,
                             int32 BowmanCount, battle::BattlePlatform Platform = battle::BattlePlatform::None,
                             float HalfLane = 0.f, const FRegimentEraTroop* RangedTroop = nullptr,
                             int32 SourceGroup = 0)
    {
        const auto* PlatformTroop = RegimentEraCatalog::PlatformTroop(Defenders, Platform);
        if (Platform != battle::BattlePlatform::None && !PlatformTroop)
            return;
        if (bBansrotDefenders)
            BowmanCount = 0;
        auto* Reserve = SourceGroup > 0 ? &Reserves[SourceGroup - 1] : nullptr;
        if (Reserve)
        {
            const int32 InfantryCount = FMath::Min(Count - BowmanCount, int32(Reserve->Infantry.size()));
            BowmanCount = FMath::Min(BowmanCount, int32(Reserve->Bowmen.size()));
            Count = BowmanCount + InfantryCount;
            if (Count == 0)
                return;
        }
        battle::RegimentSpec Post;
        Post.id = {NextPost++};
        Post.team = DefendingTeam;
        Post.name = TCHAR_TO_UTF8(*Name.ToString());
        Post.pose = Pose;
        Post.formation.columns = uint32(Count);
        Post.formation.spacing_m = StationSpacing;
        Post.speed = 0.f;
        Post.wall_detachment = true;
        Scenario.regiments.push_back(Post);
        for (int32 Member = 0; Member < Count; ++Member)
        {
            auto Slot = Pose;
            const float Offset = (float(Member) - .5f * (Count - 1)) * StationSpacing;
            Slot.position = Slot.position + battle::Right(Pose.yaw) * (Offset + FMath::Sign(Offset) * HalfLane);
            const bool bBowman = Member >= Count - BowmanCount;
            if (Reserve)
            {
                auto& Available = bBowman ? Reserve->Bowmen : Reserve->Infantry;
                auto& Figure = Scenario.units[Available.back()];
                Available.pop_back();
                Figure.regiment = Post.id;
                Figure.pose = Slot;
                continue;
            }
            battle::UnitSpec Unit;
            Unit.id = {NextUnit++};
            Unit.regiment = Post.id;
            Unit.pose = Slot;
            Unit.platform = Platform;
            Unit.archer = bBowman || PlatformTroop;
            const auto& Troop = PlatformTroop ? *PlatformTroop : Unit.archer && RangedTroop ? *RangedTroop
                : Defenders.Troops[int32(Unit.archer ? ERegimentEraRole::Archers : ERegimentEraRole::Swords)];
            Unit.name = TCHAR_TO_UTF8(*Troop.Name);
            Unit.ranged_weapon = Troop.RangedWeapon;
            Unit.ammunition = Troop.Ammunition;
            Unit.health = Troop.Health;
            Unit.speed = Troop.Speed;
            Unit.armour = Troop.Armour;
            Unit.weapon = Troop.Weapon;
            if (bBansrotDefenders)
                battle::ApplyBansrotTraits(Unit, battle::BansrotProfile::Sword);
            Scenario.units.push_back(Unit);
        }
    };

    const auto Gate = battle::MarchFortressGatehouse(Fortress);
    const auto Court = bPalaepaphos ? battle::MarchPalaepaphosCourt(Fortress) : std::nullopt;
    const auto* Slingers = bPalaepaphos ? RegimentEraCatalog::RangedTroop(Defenders, ERegimentRangedClass::Sling) : nullptr;
    int32 PostNumber[4] = {};
    for (const auto& Segment : Scenario.siege_segments)
    {
        if (Segment.kind != battle::SiegeSegmentKind::Wall)
            continue;
        const auto& Wall = Segment.bounds;
        const battle::Vec3 Center{.5f * (Wall.min_x + Wall.max_x), .5f * (Wall.min_y + Wall.max_y), Fortress.walk_height};
        const auto Local = Center - Fortress.center;
        const bool bAlongX = FMath::IsNearlyEqual(FMath::Abs(Local.y), Fortress.half_height, .002f);
        const int32 Side = bAlongX ? (Local.y < 0.f ? 0 : 1) : (Local.x < 0.f ? 2 : 3);
        const float Along = bAlongX ? Local.x : Local.y;
        const float Length = bAlongX ? Wall.max_x - Wall.min_x : Wall.max_y - Wall.min_y;
        // Guard the western approach, leaving room where the ladders meet the wall.
        if ((!bDaykan && ((bAlongX && (Along > -4.9f || Along < -16.f)) ||
            (Side == 3 && (FMath::Abs(Along) < 4.5f || FMath::Abs(Along) > 10.1f)) ||
            (Side == 2 && FMath::Abs(Center.y - Fortress.ladder_tops[0].y) < Length * .5f))) ||
            (bDaykan && std::ranges::any_of(Fortress.ladder_tops, [&](battle::Vec3 Top) {
                return Top.x >= Wall.min_x && Top.x <= Wall.max_x && Top.y >= Wall.min_y && Top.y <= Wall.max_y;
            })))
            continue;
        const int32 Count = bPalaepaphos ? 3 : Side == 2 ? 5 : 4;
        AddPost(FText::Format(NSLOCTEXT("RegimentMission", "FortressPostNumber", "{0} · пост {1}"),
                    Sides[Side].Name, ++PostNumber[Side]), {Center, Sides[Side].Yaw}, Count,
                FMath::Min(1.05f, .84f * Length / (Count - 1)), Count - 1,
                battle::BattlePlatform::None, 0.f, nullptr, bDaykan ? 2 : 0);
        // The west section just south of the gate has space between its end and the standing guards.
        if (Slingers && Side == 2 && FMath::IsNearlyEqual(Wall.max_y, Court ? Court->Point(-7.5f, 0.f).y : Gate.min_y))
            AddPost(NSLOCTEXT("RegimentMission", "FortressGateSlingers", "Западная стена · пращники"),
                {Center, Sides[Side].Yaw}, 2, .75f * Length, 2, battle::BattlePlatform::None, 0.f, Slingers);
    }

    const auto Towers = battle::MarchFortressTowers(Fortress);
    const bool bCastingTowerOccupied = bDaykan && Defenders.MagicSchools.Num() == CircleMageCount;
    const float TowerScale = battle::MarchFortressTowerHalfWidth(Fortress) / 2.5f;
    for (std::size_t Index = 0; Index < Towers.size(); ++Index)
    {
        auto Center = Towers[Index];
        Center.z = battle::MarchFortressTowerWalkHeight(Fortress);
        // The casting gallery holds the mages. Its archers stay in their company;
        // the second citadel ballista covers the courtyard from the opposite corner.
        if (bCastingTowerOccupied && Index == DaykanCastingTower)
            continue;
        const bool bWest = Center.x < Fortress.center.x;
        const bool bRelocatedBallista = bCastingTowerOccupied && Index == 3;
        const bool bBallista = !bPalaepaphos && (bWest || bRelocatedBallista) &&
            RegimentEraCatalog::PlatformTroop(Defenders, battle::BattlePlatform::Ballista);
        const float Yaw = bWest ? battle::Pi : 0.f;
        const auto Archers = Center + battle::Forward(Yaw) * ((bDaykan ? 1.12f : 1.85f) * TowerScale);
        // Leave the center of the tower's firing line open between the archers.
        AddPost(FText::Format(NSLOCTEXT("RegimentMission", "FortressTowerArchers", "Башня {0} · лучники"),
                    int32(Index + 1)), {Archers, Yaw}, 4, (bDaykan ? .72f : 1.15f) * TowerScale, 4,
                battle::BattlePlatform::None, (bBallista && !bDaykan) ? .5f * TowerScale : 0.f, nullptr, bDaykan ? 2 : 0);
        if (bBallista)
            AddPost(FText::Format(NSLOCTEXT("RegimentMission", "FortressTowerBallista", "Башня {0} · баллиста"),
                        int32(Index + 1)), {Center, bRelocatedBallista ? battle::Pi : Yaw}, 1, 1.f, 1, battle::BattlePlatform::Ballista);
    }

    const float GateY = .5f * (Gate.min_y + Gate.max_y);
    const auto OuterGate = std::ranges::find(Scenario.siege_segments, battle::SiegeSegmentKind::OuterGate,
        &battle::SiegeSegmentSpec::kind);
    battle::Vec3 GatePost{.5f * (Gate.min_x + Gate.max_x) - 1.85f * TowerScale,
        GateY, battle::MarchFortressGateWalkHeight(Fortress)};
    if (Court)
        GatePost = Court->Point(1.25f, -5.f) + battle::Vec3{0.f, 0.f, battle::MarchFortressGateWalkHeight(Fortress)};
    AddPost(NSLOCTEXT("RegimentMission", "FortressGateArchers", "Надвратная башня · лучники"),
        {GatePost, battle::Pi}, 4, 1.15f * TowerScale, 4, battle::BattlePlatform::None, 0.f, nullptr, bDaykan ? 2 : 0);

    const float Scale = Fortress.wall_half_thickness / .8f;
    using DeckKind = battle::MarchFortressDeckKind;
    const auto PostOnDeck = [&](const battle::MarchFortressDeck& Deck, float ForwardOffset, int32 Count, float PostSpacing,
                                int32 Archers, int32 Group, FText Name)
    {
        const auto Point = (Deck.center + battle::Forward(Deck.outward_yaw) * ForwardOffset) * Scale;
        AddPost(Name, {Point, Deck.outward_yaw}, Count, PostSpacing * Scale, Archers,
                battle::BattlePlatform::None, 0.f, nullptr, Group);
    };
    for (const auto& Deck : battle::MarchAuxiliaryFortressDecks(Fortress))
    {
        switch (Deck.kind)
        {
        case DeckKind::Rampart:
            PostOnDeck(Deck, 0.f, 4, 1.04f, 3, 1,
                NSLOCTEXT("RegimentMission", "DaykanCurtainPost", "Внешняя стена · пост"));
            break;
        case DeckKind::SquareTower:
            // Six stations fit along the parapet, with the center behind them clear.
            PostOnDeck(Deck, 1.56f, 6, .75f, 6, 1,
                NSLOCTEXT("RegimentMission", "DaykanSquareTowerPost", "Квадратная башня · пост"));
            if (Deck.center.x == -50.f && (Deck.center.y == -45.f || Deck.center.y == 5.f))
                AddPost(NSLOCTEXT("RegimentMission", "DaykanOuterBallista", "Внешняя башня · баллиста"),
                    {Deck.center * Scale, Deck.outward_yaw}, 1, 1.f, 1, battle::BattlePlatform::Ballista);
            break;
        case DeckKind::RoundTower:
            PostOnDeck(Deck, 1.07f, 4, .76f, 4, 1,
                NSLOCTEXT("RegimentMission", "DaykanRoundTowerPost", "Круглая башня · лучники"));
            break;
        case DeckKind::Gatehouse:
            PostOnDeck(Deck, 1.62f, 4, .94f, 4, 1,
                NSLOCTEXT("RegimentMission", "DaykanOuterGatePost", "Внешние ворота · лучники"));
            break;
        case DeckKind::Keep:
            PostOnDeck(Deck, Deck.center.z > 10.f ? 1.20f : 0.f, Deck.center.z > 10.f ? 4 : 3,
                .94f, Deck.center.z > 10.f ? 4 : 3, Deck.center.z > 10.f ? 1 : 3,
                NSLOCTEXT("RegimentMission", "OutpostKeepPost", "Донжон · лучники"));
            break;
        case DeckKind::Passage:
            break;
        }
    }

    auto& Setup = *Scenario.command_setup;
    for (auto& Task : Setup.missions)
    {
        const auto Node = std::ranges::find(Setup.hierarchy.nodes, Task.recipient, &battle::command::CommandNode::id);
        if (Node == Setup.hierarchy.nodes.end())
            continue;
        Task.intent.target_regiment = {};
        Task.intent.objective_position = Fortress.center;
        if (Node->team == DefendingTeam)
        {
            Task.action = battle::command::TaskKind::Defend;
            // CastleTown's keep occupies the geometric centre of the inner curtain.
            if (Fortress.castle_town)
                Task.intent.objective_position = {Fortress.center.x - 7.5f * (Fortress.walk_height / 7.2f),
                                                  GateY, Fortress.center.z};
            Task.intent.objective_radius_m = 15.f;
        }
        else
        {
            Task.action = battle::command::TaskKind::MoveToArea;
            Task.intent.objective_position.x = (bDaykan ? OuterGate->bounds.min_x : Gate.min_x) - 3.5f;
            Task.intent.objective_position.y = bDaykan ? .5f * (OuterGate->bounds.min_y + OuterGate->bounds.max_y) : GateY;
            Task.intent.objective_radius_m = 4.f;
        }
        Task.authority.may_pursue = false;
        Task.authority.pursuit_limit_m.reset();
    }

    // Independent artillery command roots hold their assigned firing lanes.
    // The main army remains free to advance without dragging its batteries toward the gate.
    namespace Command = battle::command;
    auto& Nodes = Setup.hierarchy.nodes;
    if (bDaykan)
    {
        for (auto& Group : Nodes)
        {
            if (Group.team != DefendingTeam || Group.level != Command::Level::Group || Group.children.empty())
                continue;
            const auto& Lead = Preset.Roster[int32(Group.children.front().value - 1)];
            switch (Lead.Group)
            {
            case 1: Group.name = TCHAR_TO_UTF8(*NSLOCTEXT("RegimentMission", "DaykanOuterLine", "Внешний рубеж").ToString()); break;
            case 2: Group.name = TCHAR_TO_UTF8(*NSLOCTEXT("RegimentMission", "DaykanCitadelLine", "Гарнизон цитадели").ToString()); break;
            case 3: Group.name = TCHAR_TO_UTF8(*NSLOCTEXT("RegimentMission", "DaykanRelief", "Подкрепление Витала").ToString()); break;
            }
        }
    }
    for (auto& Group : Nodes)
    {
        if (Group.level != Command::Level::Group || Group.team == DefendingTeam || Group.children.size() != 1)
            continue;
        const auto Leaf = std::ranges::find(Nodes, Group.children.front(), &Command::CommandNode::id);
        if (Leaf == Nodes.end() || !std::ranges::any_of(Scenario.units, [&](const auto& Unit) {
            return Unit.regiment == Leaf->regiment && Unit.platform == battle::BattlePlatform::Catapult;
        }))
            continue;
        const auto Station = std::ranges::find(Scenario.regiments, Leaf->regiment, &battle::RegimentSpec::id);
        if (Station == Scenario.regiments.end())
            continue;
        const auto Army = std::ranges::find(Nodes, Group.parent, &Command::CommandNode::id);
        if (Army != Nodes.end())
            std::erase(Army->children, Group.id);
        Group.parent = {};
        Group.sector_role = Command::SectorRole::Detached;
        Group.name = TCHAR_TO_UTF8(*(Station->pose.position.y < Fortress.center.y
            ? NSLOCTEXT("RegimentMission", "FortressSouthernBattery", "Южная осадная батарея")
            : NSLOCTEXT("RegimentMission", "FortressNorthernBattery", "Северная осадная батарея")).ToString());

        Command::CommandTask FirePost;
        FirePost.recipient = Group.id;
        FirePost.action = Command::TaskKind::HoldArea;
        FirePost.intent.objective_position = Station->pose.position;
        FirePost.intent.objective_radius_m = 3.f;
        FirePost.status = Command::TaskStatus::Active;
        Setup.missions.push_back(FirePost);
    }
    Scenario.rules.local_player_signals = true;
}

void PrepareNarvaGuards(battle::Scenario& Scenario)
{
    namespace Command = battle::command;
    auto& Setup = *Scenario.command_setup;
    auto& Nodes = Setup.hierarchy.nodes;

    // Each work's guard is a standing command. The rest of the Russian army
    // can react to a breakthrough without ordering the guards out of the works.
    for (auto& Group : Nodes)
    {
        if (Group.team != 1 || Group.level != Command::Level::Group || Group.children.size() != 1)
            continue;
        const auto Leaf = std::ranges::find(Nodes, Group.children.front(), &Command::CommandNode::id);
        if (Leaf == Nodes.end())
            continue;
        const auto Guard = std::ranges::find(Scenario.regiments, Leaf->regiment, &battle::RegimentSpec::id);
        if (Guard == Scenario.regiments.end() || !battle::RedoubtInteriorAt(Scenario.obstacles, Guard->pose.position))
            continue;

        const auto Army = std::ranges::find(Nodes, Group.parent, &Command::CommandNode::id);
        if (Army != Nodes.end())
            std::erase(Army->children, Group.id);
        Group.parent = {};
        Group.sector_role = Command::SectorRole::Detached;

        Command::CommandTask Post;
        Post.recipient = Group.id;
        Post.action = Command::TaskKind::HoldArea;
        Post.intent.objective_position = Guard->pose.position;
        Post.intent.objective_radius_m = 2.f;
        Post.status = Command::TaskStatus::Active;
        Setup.missions.push_back(Post);
    }
}
}

namespace
{
void DeployAutonomousTrolls(battle::Scenario& Scenario)
{
    std::array<std::vector<battle::UnitSpec*>, MissionRosterCapacity> TrollsBySlot;
    std::vector<battle::RegimentSpec> Independent;
    const auto SetSingleTroll = [](battle::RegimentSpec& Regiment, battle::UnitSpec& Unit, battle::Pose Pose)
    {
        Regiment.pose = Pose;
        Regiment.formation.columns = 1;
        Regiment.autonomous_single_figure = true;
        Regiment.disallow_temporary_command = true;
        Regiment.disallow_testudo = true;
        Regiment.center_command_ranks = false;
        Unit.regiment = Regiment.id;
        Unit.independent_team = -1;
        Unit.pose = Pose;
    };
    for (auto& Unit : Scenario.units)
    {
        if (Unit.monster_kind != battle::MonsterKind::Troll)
            continue;
        if (Unit.regiment)
        {
            if (Unit.regiment.value <= MissionRosterCapacity)
                TrollsBySlot[Unit.regiment.value - 1].push_back(&Unit);
            continue;
        }
        auto& Regiment = Independent.emplace_back();
        Regiment.id = {Unit.id.value};
        Regiment.team = Unit.independent_team;
        Regiment.name = Unit.name;
        Regiment.rally_point = Unit.pose.position;
        Regiment.formation = {1, 2.9f, .75f};
        Regiment.speed = Unit.speed;
        SetSingleTroll(Regiment, Unit, Unit.pose);
    }
    for (auto& Regiment : Scenario.regiments)
    {
        if (!Regiment.id || Regiment.id.value > MissionRosterCapacity)
            continue;
        const auto Slot = Regiment.id.value - 1;
        const auto& Trolls = TrollsBySlot[Slot];
        if (Trolls.empty())
            continue;
        const auto Original = Regiment;
        const auto Poses = battle::BuildFormationSlots(Original.formation, Original.pose, uint32(Trolls.size()));
        for (size_t Index = 0; Index < Trolls.size(); ++Index)
        {
            auto& Single = Index == 0 ? Regiment : Independent.emplace_back(Original);
            if (Index != 0)
                Single.id = {FirstSplitTrollRegimentId + (Index - 1) * MissionRosterCapacity + Slot};
            Single.rally_point = Original.rally_point + (Poses[Index].position - Original.pose.position);
            SetSingleTroll(Single, *Trolls[Index], Poses[Index]);
        }
    }
    Scenario.regiments.insert(Scenario.regiments.end(), Independent.begin(), Independent.end());
}
}

battle::Scenario BuildPresetBattle(const FMissionPreset& Preset, std::span<const battle::MarchRegiment> Opening,
    EMissionDeployment Deployment, std::span<const battle::SceneryCover> ScreenCover)
{
    return BuildPresetBattle(Preset, Opening, Deployment, ScreenCover, nullptr);
}

battle::Scenario BuildPresetBattle(const FMissionPreset& Preset, std::span<const battle::MarchRegiment> Opening,
    EMissionDeployment Deployment, std::span<const battle::SceneryCover> ScreenCover,
    TMap<uint64, battle::RegimentId>* AuthoredCompanies)
{
    if (AuthoredCompanies)
        AuthoredCompanies->Reset();
    const FRegimentEraDefinition* Era = nullptr;
    const FRegimentEraFaction* Factions[TeamCount] = {};
    if (Preset.Era.IsSet())
    {
        Era = RegimentEraCatalog::Find(Preset.Era.Id);
        if (!Era || Era->Version != Preset.Era.Version)
            return {};
        Factions[0] = RegimentEraCatalog::FindFaction(*Era, Preset.Era.BlueFaction);
        Factions[1] = RegimentEraCatalog::FindFaction(*Era, Preset.Era.OrangeFaction);
        if (!Factions[0] || !Factions[1])
            return {};
    }
    else
    {
        for (const auto& Entry : Preset.Roster)
            if (Entry.bEnabled && Entry.Platform != battle::BattlePlatform::None)
                return {};
    }

    const auto Roster = DeploymentRoster(Preset);
    const auto InfantrySetup = MissionInfantrySetup(Roster, Era, Factions[0], Factions[1]);
    const bool bDefendingCrest = Preset.Objective.Goal == EMissionGoal::HillDefense;
    const bool bSinenaBridge = Preset.Terrain == battle::MarchTerrain::SinenaBridge;
    const bool bFirstEncounter = Preset.Id == MissionFirstEncounterId;
    // Authored magical battles specify their own casters.
    const bool bStoryCasters = RegimentMergon::FindEpisode(Preset.Id) != nullptr || Preset.Id == MissionBansrotId;
    const auto BlueLead = std::ranges::find(Opening, 0, &battle::MarchRegiment::team);
    const bool bFortress = battle::MarchHasFortress(Preset.Terrain);
    const auto Defender = FortressDefendingTeam(Preset);
    const bool bReverseFacing = (bDefendingCrest || bFortress) && BlueLead != Opening.end() && battle::Forward(BlueLead->pose.yaw).x < 0.f;
    FMissionMagicCircles MagicCircles;
    std::array<const FMissionTimeLoadout*, TeamCount> TimeLoadouts{};
    uint8 OrcCommandTeams = 0;
    const bool bIndividualTraining = Preset.Tutorial == ERegimentTutorial::Mage || Preset.Tutorial == ERegimentTutorial::Dragon;
    if (Era && Era->Id == TEXT("magical_medieval"))
        for (int32 Team = 0; Team < TeamCount; ++Team)
        {
            const auto& Faction = *Factions[Team];
            const auto& Schools = Faction.MagicSchools;
            if (!bStoryCasters && Faction.Id == TEXT("elves") && Schools.Contains(battle::MagicSchool::Time))
                TimeLoadouts[Team] = &Preset.Era.TimeLoadouts[Team];
            if (Faction.Id == TEXT("orcs") && !Preset.Era.UsesMountedOrcCommander(Team))
                OrcCommandTeams |= uint8(1u << Team);
            if (!bStoryCasters && !bSinenaBridge && !bIndividualTraining && ((Faction.Id == TEXT("humans") && Schools.Num() == CircleMageCount) ||
                (Faction.Id == TEXT("undead") && Schools.Num() == 1 && Schools[0] == battle::MagicSchool::Grave)))
                MagicCircles[Team] = Schools;
        }
    auto Scenario = BuildMissionBattleWithCircles(Roster, Opening, Preset.Terrain, Deployment,
        Preset.bRegimentTactics, Preset.Field, RegimentFigureTarget(Preset),
        Preset.bRegimentTactics && Era && Era->Rules.linear_infantry, IncludesArmyStaff(Preset, Era), InfantrySetup,
        bReverseFacing, MagicCircles, ChronicleFootCommandTeam(Preset),
        Preset.Era.Id == MagicalMedievalEraId ? Defender.value_or(INDEX_NONE) : INDEX_NONE,
        Preset.Era.Id == MagicalMedievalEraId,
        Preset.Id == MissionCopperRoadBridgeId || Preset.Id == MissionLargeCopperRoadBridgeId
            ? Preset.Objective.Crossing : INDEX_NONE, OrcCommandTeams,
        Preset.Era.Id == MagicalMedievalEraId ? &Preset : nullptr, Factions, TimeLoadouts, Preset.PaintedTerrain);
    if (!Scenario.command_setup)
        return {};
    if (Preset.Objective.Goal == EMissionGoal::Eliminate && Scenario.command_setup)
    {
        // This is a terrain checkpoint. Enemy identity and position come from contact reports in battle.
        const float SearchDepth = FMath::Clamp(.20f * Preset.Field.HalfWidth(), 12.f, 24.f);
        const auto BlueArmy = ArmyId(0, MissionRosterExtent(Preset.Roster));
        for (auto& Task : Scenario.command_setup->missions)
        {
            const bool bBlueArmy = Task.recipient == BlueArmy;
            Task.intent.target_regiment = {};
            Task.intent.objective_position = {bBlueArmy ? SearchDepth : -SearchDepth, 0.f, 0.f};
            if (bFirstEncounter && bBlueArmy)
                Task.action = battle::command::TaskKind::MoveToArea;
            Task.authority.pursuit_limit_m.reset();
        }
    }
    if (IsCrestObjective(Preset.Objective.Goal) && Scenario.hill)
        if (const auto Crest = battle::HillObjectiveCrest(*Scenario.hill))
            Scenario.objective = battle::ScenarioObjective{
                {Crest->center.x, Crest->center.y, 0.f}, FMath::Min(Crest->radius_x_m, Crest->radius_y_m), bDefendingCrest ? 0 : 1};
    if (Preset.Objective.Goal == EMissionGoal::Breakthrough && Preset.Objective.Breakthrough)
    {
        const auto& Zone = *Preset.Objective.Breakthrough;
        Scenario.objective = battle::ScenarioObjective{{Zone.X, Zone.Y, 0.f}, Zone.Radius, 1};
        if (RegimentMergon::FindEpisode(Preset.Id))
        {
            const auto Blue = ArmyId(0, MissionRosterExtent(Preset.Roster));
            for (auto& Task : Scenario.command_setup->missions)
            {
                const bool bReliefOrAssault = Task.recipient == Blue;
                Task.action = bReliefOrAssault ? battle::command::TaskKind::Attack : battle::command::TaskKind::Defend;
                Task.intent.target_regiment = {};
                Task.intent.objective_position = Scenario.objective->center;
                Task.intent.objective_radius_m = Zone.Radius;
                Task.authority.pursuit_limit_m = Zone.Radius;
                Task.authority.may_pursue = bReliefOrAssault;
            }
        }
    }
    if (Preset.Objective.Goal == EMissionGoal::Crossing)
    {
        const auto Crossings = battle::MarchCrossingsFor(Preset.Terrain);
        const int32 Index = Preset.Terrain == battle::MarchTerrain::StirlingBridge ? 0 : Preset.Objective.Crossing;
        if (Index >= 0 && size_t(Index) < Crossings.size())
        {
            const auto& Crossing = Crossings[Index];
            const float Inset = bSinenaBridge ? 13.f : 2.f;
            const float Bank = (Preset.Objective.CrossingTeam == 0 ? 1.f : -1.f) *
                (battle::MarchCrossingBankX(Preset.Terrain) + Inset);
            Scenario.objective = battle::ScenarioObjective{{Bank, Crossing.y, 0.f},
                bSinenaBridge ? 6.f : Crossing.half_width, 1 - Preset.Objective.CrossingTeam};
        }
    }
    const FGuid NarvaId(0x845BCC52, 0xB6655AA6, 0xA8E31464, 0x0A1E99B2);
    if (Preset.HistoricalIdentity == NarvaId && Deployment == EMissionDeployment::AuthoredStart)
        PrepareNarvaGuards(Scenario);

    // The breakthrough line is a victory condition behind a contested front. Keep the
    // opening contact assignments so the defenders do not abandon their own center.
    if (Scenario.objective && Scenario.command_setup && Preset.Objective.Goal != EMissionGoal::Breakthrough)
    {
        using namespace battle::command;
        const auto& Objective = *Scenario.objective;
        const FGuid WaterlooRidge(0x7E801C0A, 0x1E9941BD, 0x983E0DFE, 0x4DC07B33);
        const bool bWaterlooRidge = Preset.HistoricalIdentity == WaterlooRidge &&
            Preset.Objective.Goal == EMissionGoal::HillHold;
        auto& Setup = *Scenario.command_setup;
        for (auto& Task : Setup.missions)
        {
            const auto Recipient = std::ranges::find(Setup.hierarchy.nodes, Task.recipient, &CommandNode::id);
            if (Recipient == Setup.hierarchy.nodes.end() || Recipient->level != Level::Army)
                continue;
            const bool bDefending = Recipient->team == Objective.defending_team;
            // A movement order cannot clear enemy formations occupying the only crossing.
            // The Legion attacks observed defenders and resumes its search toward the far bank.
            Task.action = bDefending ? TaskKind::Defend : bSinenaBridge ? TaskKind::Attack : TaskKind::MoveToArea;
            Task.intent.target_regiment = {};
            Task.intent.objective_position = Objective.center;
            if (!bDefending && Preset.Terrain == battle::MarchTerrain::Waterloo)
                Task.intent.objective_position.y += .55f * Objective.radius_m;
            Task.intent.objective_radius_m = Objective.radius_m;
            Task.authority.may_pursue = bSinenaBridge && !bDefending;
            Task.authority.pursuit_limit_m.reset();
            // Attack along the bridge up to its southern abutment. The tower detachment
            // on the approach is outside this objective and beyond the Legion's melee reach.
            if (Task.authority.may_pursue)
                Task.authority.pursuit_limit_m = FMath::Abs(Objective.center.x) + battle::SinenaBridgeHalfLength;
            if (!bDefending && bWaterlooRidge)
            {
                Task.authority.may_pursue = true;
                Task.authority.pursuit_limit_m = 1.5f * Objective.radius_m;
            }
        }
    }
    if (Era)
    {
        if (Era->Id == TEXT("napoleonic"))
            Scenario.skirmisher_cover.assign(ScreenCover.begin(), ScreenCover.end());
        Scenario.rules = Era->Rules;
        const bool bMagicalMedieval = Era->Id == TEXT("magical_medieval");
        Scenario.rules.reference_grave_mana = bMagicalMedieval;
        Scenario.rules.automatic_magic = bMagicalMedieval;
        Scenario.rules.regiment_tactics = Preset.bRegimentTactics;
        Scenario.rules.mixed_rank_tactics = Preset.bRegimentTactics;
        Scenario.rules.sustained_melee = Preset.bRegimentTactics;
        Scenario.rules.controlled_arrow_aim = true;
        struct FSlotTroops
        {
            const FRegimentEraFaction* Faction{};
            const FRegimentEraTroop* Mounted{};
            const FRegimentEraTroop* Ranged{};
            const FRegimentEraTroop* Platform{};
            const FRegimentEraInfantryProfile* Infantry{};
        };
        std::array<FSlotTroops, MissionRosterCapacity> TroopsBySlot{};
        for (auto& Regiment : Scenario.regiments)
        {
            const int32 Slot = int32(Regiment.id.value - 1);
            const auto Entry = Roster[Slot].Clamped();
            const auto* RosterFaction = RegimentEraCatalog::RosterFaction(Era, Factions[Regiment.team], Entry);
            if (!RosterFaction)
                return {};
            const auto& Faction = *RosterFaction;
            auto& Troops = TroopsBySlot[Slot];
            Troops = {&Faction, RegimentEraCatalog::MountedTroop(Faction, Entry.MountedClass, Entry.MountedProfile),
                RegimentEraCatalog::RangedTroop(Faction, Entry.RangedClass),
                RegimentEraCatalog::PlatformTroop(Faction, Entry.Platform),
                InfantrySetup[Slot].Profile};
            if (IsBansrot(&Faction) ? Entry.bCavalry : (!Troops.Mounted || !Troops.Ranged))
                return {};
            if (!Entry.InfantryProfile.IsEmpty() && !Troops.Infantry)
                return {};
            if (Entry.Platform != battle::BattlePlatform::None && !Troops.Platform)
                return {};
            if (bMagicalMedieval)
            {
                const auto& Profile = Entry.InfantryProfile;
                const bool bLegionaries = Faction.Id == TEXT("undead") && !Entry.bCavalry && !Troops.Platform &&
                    (Profile == TEXT("undead_swords") || Profile == TEXT("undead_veteran_swords") ||
                     (Profile.IsEmpty() && Entry.Swords > 0 && !Entry.Spearmen && !Entry.Archers));
                Regiment.siege_testudo = bLegionaries;
                Regiment.disallow_testudo = !bLegionaries;
            }
            ERegimentEraRole Role = ERegimentEraRole::Swords;
            if (Entry.bCavalry)
                Role = ERegimentEraRole::Mounted;
            else if (Entry.Spearmen >= Entry.Swords && Entry.Spearmen >= Entry.Archers)
                Role = ERegimentEraRole::Spearmen;
            else if (Entry.Archers > Entry.Swords)
                Role = ERegimentEraRole::Archers;
            const auto& Troop = Troops.Infantry ? Troops.Infantry->Troop : Troops.Platform ? *Troops.Platform
                : Role == ERegimentEraRole::Mounted ? *Troops.Mounted
                : Role == ERegimentEraRole::Archers ? *Troops.Ranged : Faction.Troops[int32(Role)];
            const bool bLightFieldGun = Entry.Platform == battle::BattlePlatform::FieldGun &&
                Entry.FieldGunClass == battle::FieldGunClass::Light;
            if (bLightFieldGun)
                Regiment.speed = battle::SiegeTravelLimit(Entry.Platform, Entry.FieldGunClass);
            else if (Troops.Platform)
                Regiment.speed = Troop.Speed;
            else if (Entry.bCavalry)
                Regiment.speed = Troop.Speed * (5.2f / 6.4f);
            else if (Troops.Infantry)
                Regiment.speed = Troop.Speed;
            Regiment.requires_undead_leadership = bMagicalMedieval && Faction.Id == TEXT("undead");
            Regiment.long_range_skirmish = bMagicalMedieval && Faction.Id == TEXT("elves") &&
                !Entry.bCavalry && Regiment.loose_skirmish && Troop.RangedWeapon == battle::RangedWeapon::Bow;
            const FString TroopName = bLightFieldGun
                ? NSLOCTEXT("RegimentMission", "HorseArtillery", "Конная батарея").ToString() : Troop.Name;
            Regiment.name = (Entry.IsSoloFigure() || Entry.IsTrollCompany()) ? TCHAR_TO_UTF8(*TroopName)
                : TCHAR_TO_UTF8(*FString::Printf(TEXT("%s · %s %d"),
                    *Faction.Name, *TroopName, MissionTeamSlot(Slot) + 1));
            for (auto& Node : Scenario.command_setup->hierarchy.nodes)
                if (Node.regiment == Regiment.id)
                    Node.name = Regiment.name;
        }
        for (auto& Node : Scenario.command_setup->hierarchy.nodes)
        {
            if (Node.level == battle::command::Level::Army)
                Node.name = TCHAR_TO_UTF8(*FString::Printf(TEXT("Командующий · %s"), *Factions[Node.team]->Name));
        }

        TSet<uint64> CommandFigures;
        TSet<uint64> RegimentCommanders;
        for (const auto& Officer : Scenario.officers)
        {
            CommandFigures.Add(Officer.unit.value);
            if (bMagicalMedieval && Officer.role == 2)
                RegimentCommanders.Add(Officer.unit.value);
        }
        for (auto& Unit : Scenario.units)
        {
            if (!Unit.regiment)
                continue;
            const int32 Slot = int32(Unit.regiment.value - 1);
            const auto& Troops = TroopsBySlot[Slot];
            const bool bStaff = CommandFigures.Contains(Unit.id.value);
            const bool bPlatform = Troops.Platform && !bStaff;
            const auto* Infantry = bStaff ? nullptr : Troops.Infantry;
            if (bPlatform)
            {
                Unit.platform = Preset.Roster[Slot].Platform;
                Unit.field_gun_class = Preset.Roster[Slot].FieldGunClass;
                const bool bEngine = battle::IsSiegeEngine(Unit.platform);
                Unit.troop = bEngine ? battle::UnitTroop::Infantry : battle::UnitTroop::Mounted;
                Unit.archer = bEngine || Troops.Platform->RangedWeapon != battle::RangedWeapon::None;
            }
            if (Infantry)
            {
                Unit.archer = Infantry->Role == ERegimentEraRole::Archers;
                Unit.troop = Infantry->Role == ERegimentEraRole::Spearmen
                    ? battle::UnitTroop::Spearman : battle::UnitTroop::Infantry;
            }
            const auto Role = Unit.troop == battle::UnitTroop::Spearman ? ERegimentEraRole::Spearmen : ERegimentEraRole::Swords;
            TOptional<FRegimentEraTroop> FieldGun;
            if (bPlatform && Unit.platform == battle::BattlePlatform::FieldGun)
                FieldGun = RegimentEraCatalog::FieldGunProfile(*Troops.Platform, Unit.field_gun_class);
            const auto& Troop = FieldGun ? FieldGun.GetValue() : Infantry ? Infantry->Troop :
                bPlatform ? *Troops.Platform : Unit.troop == battle::UnitTroop::Mounted ? *Troops.Mounted
                : Unit.archer ? *Troops.Ranged : Troops.Faction->Troops[int32(Role)];
            Unit.orc = Scenario.rules.hero_era == battle::HeroEra::Magic && Troops.Faction->Id == TEXT("orcs") &&
                !bPlatform && !Roster[Slot].IsTrollCompany();
            Unit.pikeman = Scenario.rules.hero_era == battle::HeroEra::Renaissance && !bStaff &&
                Unit.troop == battle::UnitTroop::Spearman && RegimentHeroism::IsPike(Troop.ArchetypeId);
            Unit.cavalry = Troop.Cavalry;
            if (bMagicalMedieval && Troops.Faction->Id == TEXT("undead") && !bPlatform &&
                Unit.troop != battle::UnitTroop::Mounted && (!bStaff || RegimentCommanders.Contains(Unit.id.value)))
            {
                Unit.raiseable_skeleton = !Preset.Roster[Slot].HasZombieNecromancer();
            }
            if (bStaff)
            {
                if (IsBansrot(Troops.Faction))
                    battle::ApplyBansrotTraits(Unit, battle::BansrotProfile::Sword);
                continue;
            }
            Unit.royal_heavy_knight = bMagicalMedieval && Troops.Faction->Id == TEXT("humans") &&
                Unit.cavalry == battle::CavalryClass::Heavy;
            Unit.ranged_weapon = Troop.RangedWeapon;
            Unit.ammunition = Troop.Ammunition;
            if (Unit.platform == battle::BattlePlatform::Catapult && Preset.HistoricalIdentity == MissionPalaepaphosId)
                Unit.ammunition = battle::PalaepaphosCatapultAmmunition;
            Unit.kneeling_fire = Troop.bKneelingFire && Unit.archer && !bPlatform &&
                Troop.RangedWeapon == battle::RangedWeapon::Musket && Unit.troop != battle::UnitTroop::Mounted;
            Unit.name = TCHAR_TO_UTF8(*Troop.Name);
            Unit.health = Troop.Health;
            Unit.speed = Troop.Speed;
            Unit.armour = Troop.Armour;
            Unit.weapon = Troop.Weapon;
            if (Unit.platform == battle::BattlePlatform::Catapult && Preset.HistoricalIdentity == MissionDaykanId)
                Unit.weapon.range = battle::CastleTownCatapultRange;
            Unit.d20 = Troop.D20;
            if (IsBansrot(Troops.Faction))
                battle::ApplyBansrotTraits(Unit, BansrotInfantryProfile(Troop.ArchetypeId));
            if (Roster[Slot].InfantryProfile == TEXT("berserker_dual_axes"))
                Unit.equipment.push_back(battle::PairedAxesEquipmentId);
            if (bMagicalMedieval && Roster[Slot].IsTrollCompany())
                Unit.monster_kind = battle::MonsterKind::Troll;
            else if (bMagicalMedieval && Unit.platform == battle::BattlePlatform::Catapult && Troops.Faction->Id == TEXT("orcs"))
                Unit.monster_kind = battle::MonsterKind::SiegeLizard;
            if (Roster[Slot].IsDragon())
            {
                Unit.monster_kind = battle::MonsterKind::Dragon;
                Unit.archer = false;
                Unit.ranged_attack = Troop.Weapon;
                Unit.weapon = {.damage = 7.f, .range = 5.f, .cooldown_ticks = 34, .windup_ticks = 6};
                Unit.dragon_body_wound_limit = Roster[Slot].InfantryProfile == TEXT("fire_dragon") ? 4 : 3;
            }
            if (Troop.SecondaryFirearm)
            {
                Unit.ranged_weapon = battle::RangedWeapon::Musket;
                Unit.ammunition = Troop.SecondaryFirearm->Ammunition;
                Unit.ranged_attack = Troop.SecondaryFirearm->Weapon;
            }
            if (Infantry && Infantry->Pilum)
            {
                Unit.ranged_weapon = Infantry->Pilum->RangedWeapon;
                Unit.ammunition = Infantry->Pilum->Ammunition;
                Unit.ranged_attack = Infantry->Pilum->Weapon;
            }
            if (Troop.MountedJavelin)
            {
                Unit.ranged_weapon = battle::RangedWeapon::Javelin;
                Unit.ammunition = Troop.MountedJavelin->Stock;
                Unit.ranged_attack = Troop.MountedJavelin->Weapon;
            }
            if (Troop.MountedBow || Troop.MountedCrossbow)
            {
                const auto& Projectile = Troop.MountedBow ? *Troop.MountedBow : *Troop.MountedCrossbow;
                Unit.ranged_weapon = Troop.MountedBow ? battle::RangedWeapon::Bow : battle::RangedWeapon::Crossbow;
                Unit.ammunition = Projectile.Stock;
                Unit.ranged_attack = Projectile.Weapon;
            }
        }
    }
    if (Preset.bSmokeExercise && !Era)
    {
        for (auto& Unit : Scenario.units)
            if (Unit.archer)
            {
                Unit.ranged_weapon = battle::RangedWeapon::Gunpowder;
                Unit.ammunition = 6;
                Unit.weapon.range = 30.f;
                Unit.weapon.cooldown_ticks = 36;
            }
        for (auto& Regiment : Scenario.regiments)
            if (Preset.Roster[Regiment.id.value - 1].Archers > 0)
            {
                Regiment.name = TCHAR_TO_UTF8(*NSLOCTEXT("RegimentMission", "SmokeShooters", "Пороховые стрелки").ToString());
                for (auto& Node : Scenario.command_setup->hierarchy.nodes)
                    if (Node.regiment == Regiment.id)
                        Node.name = Regiment.name;
            }
    }
    if (Preset.Tutorial == ERegimentTutorial::None && !Preset.bSmokeExercise)
        for (auto& Regiment : Scenario.regiments)
        {
            const auto Entry = Preset.Roster[Regiment.id.value - 1].Clamped();
            if (Entry.Platform != battle::BattlePlatform::None)
                continue;
            if (Entry.bCavalry)
            {
                Regiment.formation.slot_stagger = .88f;
                continue;
            }
            const auto* Faction = RegimentEraCatalog::RosterFaction(Era, Factions[Regiment.team], Entry);
            const bool bSpearMajority = Entry.Spearmen >= FMath::Max(Entry.Swords, Entry.Archers);
            const bool bSwordMajority = Entry.Swords > Entry.Spearmen && Entry.Swords >= Entry.Archers;
            const bool bAncientDrill = Era && Era->Id == TEXT("ancient") &&
                (Entry.InfantryProfile == TEXT("legionaries") || Entry.InfantryProfile == TEXT("hoplites") ||
                    Entry.InfantryProfile == TEXT("sarissa_phalanx") ||
                    (Entry.InfantryProfile.IsEmpty() && Faction &&
                        ((bSwordMajority && Faction->Id == TEXT("rome")) ||
                            (bSpearMajority && (Faction->Id == TEXT("greece") || Faction->Id == TEXT("sparta") ||
                                Faction->Id == TEXT("macedon"))))));
            const bool bLinearDrill = Era && (Era->Rules.linear_infantry || Era->Id == TEXT("great_northern_war"));
            Regiment.formation.slot_stagger = bAncientDrill || bLinearDrill ? 0.f : .37f;
        }
    Scenario.rules.formed_fire_on_skirmishers = true;
    Scenario.rules.close_ranged_casualty_gaps = Preset.bRegimentTactics;
    Scenario.rules.individual_rout = Preset.bRegimentTactics && Preset.Tutorial == ERegimentTutorial::None;
    const bool bAuthoredHistoricalOpening = Preset.StartsInBattle() && Preset.HistoricalIdentity.IsValid();
    Scenario.rules.meeting_engagement = Preset.bRegimentTactics && !bFirstEncounter && !bAuthoredHistoricalOpening &&
        !Scenario.rules.linear_infantry && Preset.Objective.Goal == EMissionGoal::Eliminate &&
        Preset.Tutorial == ERegimentTutorial::None && !Preset.bSmokeExercise;
    Scenario.rules.risky_volley = Preset.bRiskyVolley;
    Scenario.rules.adaptive_battle = Preset.bAdaptiveBattle;
    if (AuthoredCompanies)
    {
        AuthoredCompanies->Reserve(int32(Scenario.units.size()));
        for (const auto& Unit : Scenario.units)
            if (Unit.regiment)
                AuthoredCompanies->Add(Unit.id.value, Unit.regiment);
    }
    if (Preset.Era.Id == MagicalMedievalEraId)
        DeployAutonomousTrolls(Scenario);
    if (Defender && Era)
    {
        Scenario.rules.meeting_engagement = false;
        PrepareFortress(Scenario, Preset, *Factions[*Defender], *Defender);
    }
    if (bSinenaBridge && Factions[0] && Factions[0]->Id == TEXT("humans"))
        PrepareSinenaBridge(Scenario, Preset, *Factions[0]);
    if (Era && Scenario.command_setup && !bStoryCasters && !bSinenaBridge)
    {
        using namespace battle::command;
        const auto& Nodes = Scenario.command_setup->hierarchy.nodes;
        for (int32 Team = 0; Team < TeamCount; ++Team)
        {
            const auto& Schools = Factions[Team]->MagicSchools;
            if (Schools.IsEmpty() || !MagicCircles[Team].IsEmpty() || TimeLoadouts[Team])
                continue;

            const int32 CasterCount = Schools.Num();
            int32 NextSchool = 0;
            const auto AssignMage = [&](const CommandNode& Node)
            {
                if (NextSchool == CasterCount || Node.team != Team)
                    return;
                if (Node.regiment && Node.regiment.value <= MissionRosterCapacity &&
                    Preset.Roster[Node.regiment.value - 1].HasZombieNecromancer())
                    return;
                const auto Officer = std::ranges::find(Scenario.officers, Node.commander, &battle::OfficerSpec::id);
                if (Officer == Scenario.officers.end() || Officer->magic_school != battle::MagicSchool::None)
                    return;
                const auto Caster = std::ranges::find(Scenario.units, Officer->unit, &battle::UnitSpec::id);
                if (Caster == Scenario.units.end() ||
                    (Node.level == Level::Regiment && Caster->troop == battle::UnitTroop::Mounted))
                    return;
                Officer->magic_school = Schools[NextSchool];
                ++NextSchool;
                Caster->troop = battle::UnitTroop::Infantry;
                Caster->cavalry = battle::CavalryClass::None;
                Caster->speed = 4.3f;
                Caster->raiseable_skeleton = false;
            };
            const auto Center = std::ranges::find_if(Nodes, [Team](const CommandNode& Node)
            { return Node.team == Team && Node.level == Level::Group && Node.sector_role == SectorRole::Center; });
            if (Center != Nodes.end())
                AssignMage(*Center);
            for (const CommandNode& Node : Nodes)
                if (Node.level == Level::Group && Node.sector_role != SectorRole::Center)
                    AssignMage(Node);
            for (const CommandNode& Node : Nodes)
                if (Node.level == Level::Regiment)
                    AssignMage(Node);
        }
    }
    if (Preset.Era.Id == MagicalMedievalEraId && Scenario.command_setup)
    {
        using namespace battle::command;
        auto& Hierarchy = Scenario.command_setup->hierarchy;
        for (int32 Team = 0; Team < TeamCount; ++Team)
        {
            std::vector<battle::OfficerSpec*> Circle;
            battle::Vec3 Center{};
            for (auto& Officer : Scenario.officers)
                if (Officer.magic_circle)
                {
                    const auto Unit = std::ranges::find(Scenario.units, Officer.unit, &battle::UnitSpec::id);
                    if (Unit != Scenario.units.end() && Unit->independent_team == Team)
                    {
                        Circle.push_back(&Officer);
                        Center = Center + Unit->pose.position;
                    }
                }
            if (Circle.empty())
                continue;
            const auto Group = [&]
            {
                const auto CenterGroup = std::ranges::find_if(Hierarchy.nodes, [Team](const CommandNode& Node)
                    { return Node.team == Team && Node.level == Level::Group && Node.sector_role == SectorRole::Center && Node.parent; });
                return CenterGroup != Hierarchy.nodes.end() ? CenterGroup : std::ranges::find_if(Hierarchy.nodes,
                    [Team](const CommandNode& Node) { return Node.team == Team && Node.level == Level::Group && Node.parent; });
            }();
            if (Group == Hierarchy.nodes.end())
                continue;
            const auto& Leader = *std::ranges::find(Scenario.units, Circle.front()->unit, &battle::UnitSpec::id);
            battle::RegimentSpec Regiment;
            // High tactical IDs keep the authored roster and all its reinforcement slots intact.
            Regiment.id = {FirstMagicCircleRegimentId + uint64(Team)};
            Regiment.team = Team;
            Regiment.pose = {Center * (1.f / float(Circle.size())), Leader.pose.yaw};
            Regiment.rally_point = Regiment.pose.position;
            Regiment.formation = {5, 1.8f, .3f, battle::FormationShape::Circle};
            Regiment.speed = 3.8f;
            if (Scenario.fortress && Scenario.fortress->castle_town && Team == Scenario.fortress->defending_team &&
                Circle.front()->magic_school != battle::MagicSchool::Grave)
            {
                Regiment.formation.spacing_m *= Scenario.fortress->wall_half_thickness / .8f;
                Regiment.speed = 0.f;
            }
            Regiment.disallow_testudo = true;
            Regiment.name = Circle.front()->magic_school == battle::MagicSchool::Grave
                ? TCHAR_TO_UTF8(*NSLOCTEXT("RegimentMission", "DeathCircleRegiment", "Кольцо Смерти").ToString())
                : TCHAR_TO_UTF8(*NSLOCTEXT("RegimentMission", "PowerCircleRegiment", "Кольцо Власти").ToString());
            CommandNode Leaf;
            Leaf.id = {Regiment.id.value};
            Leaf.parent = Group->id;
            Leaf.level = Level::Regiment;
            Leaf.team = Team;
            Leaf.name = Regiment.name;
            Leaf.regiment = Regiment.id;
            Leaf.commander = Circle.front()->id;
            for (auto* Mage : Circle)
            {
                auto& Unit = *std::ranges::find(Scenario.units, Mage->unit, &battle::UnitSpec::id);
                Unit.regiment = Regiment.id;
                Unit.independent_team = -1;
                Mage->lead_dist = 14.f;
                Hierarchy.officers.push_back(CommanderProfile(Mage->id));
                if (Mage != Circle.front())
                    Leaf.succession.push_back(Mage->id);
            }
            Group->children.push_back(Leaf.id);
            for (auto& Profile : Hierarchy.officers)
                if (Profile.officer == Group->commander ||
                    std::ranges::find(Group->succession, Profile.officer) != Group->succession.end())
                    Profile.command_capacity = uint32(Group->children.size());
            Hierarchy.nodes.push_back(std::move(Leaf));
            Scenario.regiments.push_back(std::move(Regiment));
        }
    }
    RegimentCommanderProfiles::Apply(Scenario, Preset);
    RegimentMissionTutorial::PrepareScenario(Preset.Tutorial, Scenario);
    if (Scenario.command_setup && Scenario.command_setup->hierarchy.nodes.empty())
        Scenario.command_setup.reset();
    return Scenario;
}
