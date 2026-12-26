#include "Heroism.h"
#include "battle/Combat.h"
#include "battle/MagicCircle.h"
#include "MagicRules.h"
#include "battle/FortressEquipment.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/MarchMission.h"
#include "battle/Officers.h"
#include "battle/Simulation.h"
#include "battle/command/CommandAudit.h"
#include "battle/command/Services.h"
#include "ArmyStaff.h"
#include "ArtillerySupply.h"
#include "CavalryTuning.h"
#include "CombatGeometry.h"
#include "LocalMelee.h"
#include "PersonalCombatRules.h"
#include "OfficerOrderRules.h"
#include "RegimentStandardRules.h"
#include "OfficerPresence.h"
#include "FieldCombat.h"
#include "Fortress.h"
#include "battle/FortressSiege.h"
#include <array>
#include <map>
#include <set>
#include <string_view>
#include <thread>
#include <tuple>
#ifdef _MSC_VER
#include <execution>
#endif
namespace battle {
void ApplyBansrotTraits(UnitSpec &unit, BansrotProfile profile) {
    switch (profile) {
    case BansrotProfile::Sword:
        unit.weapon = {21.f, 1.85f, 20, 4};
        unit.speed = 3.65f;
        unit.d20.emplace(8, 15, 16);
        break;
    case BansrotProfile::Chain:
        unit.weapon = {18.f, 2.45f, 22, 5};
        unit.speed = 3.55f;
        unit.d20.emplace(8, 15, 16);
        break;
    case BansrotProfile::Flail:
        unit.weapon = {26.f, 2.10f, 27, 6};
        unit.speed = 3.45f;
        unit.d20.emplace(8, 15, 16);
        break;
    case BansrotProfile::Marshal:
        unit.weapon = {32.f, 2.55f, 27, 6};
        unit.speed = 3.55f;
        unit.d20.emplace(10, 16, 17);
        unit.monster_kind = MonsterKind::Troll;
        break;
    default:
        return;
    }
    unit.bansrot = profile;
    unit.archer = false;
    unit.ranged_attack.reset();
    unit.ranged_weapon = RangedWeapon::None;
    unit.ammunition = 0;
    const bool marshal = profile == BansrotProfile::Marshal;
    unit.health = marshal ? 260.f : 220.f;
    unit.armour = marshal ? 15.f : 13.f;
}

bool IsBansrotRegiment(const World &world, const RegimentState &regiment) {
    return !regiment.units.empty() && std::ranges::all_of(regiment.units, [&](UnitId id) {
        const auto *unit = FindUnit(world, id);
        return unit && unit->bansrot != BansrotProfile::None;
    });
}

namespace {
Vec3 Ground(Vec3 p) {
    return {p.x, p.y, 0.f};
}

const WeaponSpec &FiringWeapon(const UnitSpec &unit) {
    return unit.ranged_attack ? *unit.ranged_attack : unit.weapon;
}

bool IsDragonBreath(const UnitSpec &unit) {
    return EffectiveMonsterKind(unit) == MonsterKind::Dragon && unit.ranged_weapon == RangedWeapon::Arcane &&
           unit.ranged_attack.has_value();
}

float DragonDamage(float attack, const UnitState &target) {
    if (target.bansrot != BansrotProfile::None)
        return std::max(0.f, 5.f * attack - .25f * target.armour);
    return std::max(0.f, attack - target.armour);
}

int DragonBreathDefence(const World &world, const UnitState &victim) {
    return victim.d20->defense + MagicDefense(world, victim.regiment, victim.id) +
        MagicModifiers(world, victim.regiment, victim.id).ranged_defense + (IsAirbornePegasus(world, victim) ? 2 : 0);
}

bool PassesAirborneSkiffDefence(const World &world, const UnitState &source, const UnitState &skiff, int roll) {
    constexpr int HullDefence = 18, Evasion = 4;
    const auto *regiment = FindRegiment(world, source.regiment);
    const bool airborne_source = source.time_skiff ||
        (regiment && regiment->flight_capable && source.pose.position.z > 0.f);
    const int attack_bonus = (source.d20 ? source.d20->attack_bonus : 0) + MagicModifiers(world, source.regiment, source.id).attack;
    const int defence = airborne_source && skiff.d20 ? skiff.d20->defense : HullDefence;
    return roll + attack_bonus - Evasion >= defence + MagicDefense(world, skiff.regiment, skiff.id);
}

struct MantletFace {
    Vec3 origin, forward, right;
};

std::optional<Vec3> MantletImpact(std::span<const MantletFace> faces, const std::optional<TerrainHill> &hill,
                                 Vec3 from, Vec3 to, bool high_arc, float &travel_fraction) {
    constexpr float CoverReachM = 8.f;
    constexpr float ArrowDepartureHeightM = 1.16f;
    constexpr float ArrowAimHeightM = 1.02f;
    std::optional<Vec3> impact;
    for (const auto &face : faces) {
        const auto rear = to - face.origin;
        const float target_depth = -Dot(rear, face.forward);
        if (target_depth <= 0.f || target_depth > CoverReachM ||
            std::abs(Dot(rear, face.right)) > CoverReachM)
            continue;
        const float source_depth = Dot(from - face.origin, face.forward);
        if (source_depth <= 0.f)
            continue;
        const float fraction = source_depth / (source_depth + target_depth);
        if (fraction >= travel_fraction)
            continue;
        auto point = from + (to - from) * fraction;
        if (std::abs(Dot(point - face.origin, face.right)) > SiegeMantletHalfWidthM)
            continue;
        const auto ground_height = [&](Vec3 p) { return hill ? HillHeight(*hill, p) : 0.f; };
        const float start = from.z + ground_height(from) + ArrowDepartureHeightM;
        const float end = to.z + ground_height(to) + ArrowAimHeightM;
        const auto ground_span = Ground(to - from);
        const float height_span = end - start;
        const float distance = std::sqrt(Dot(ground_span, ground_span) + height_span * height_span);
        const float apex = high_arc ? std::min(3.30f, .32f * distance) : std::min(.85f, .14f * distance);
        point.z = start + height_span * fraction + 4.f * apex * fraction * (1.f - fraction) - ground_height(point);
        const float board_height = point.z - face.origin.z;
        if (board_height < SiegeMantletBoardBaseM || board_height > SiegeMantletBoardTopM)
            continue;
        travel_fraction = fraction;
        impact = point;
    }
    return impact;
}

bool IsMusket(const UnitSpec &unit) {
    return unit.ranged_weapon == RangedWeapon::Musket && !IsSiegeEngine(unit.platform);
}

bool IsHistoricalInfantryMusket(const World &world, const UnitSpec &unit) {
    return world.scenario.rules.linear_infantry && !unit.d20 &&
           unit.ranged_weapon == RangedWeapon::Musket && unit.platform == BattlePlatform::None &&
           unit.troop != UnitTroop::Mounted;
}

bool CanKneelToFire(const World &world, const UnitState &unit, const RegimentState *regiment) {
    return world.scenario.rules.linear_infantry && unit.alive &&
        unit.control == ControlMode::FormationControlled && unit.archer &&
        unit.ranged_weapon == RangedWeapon::Musket && unit.platform == BattlePlatform::None &&
        unit.troop != UnitTroop::Mounted && (unit.kneeling_fire || unit.skirmisher) &&
        !unit.skirmisher_returning && !unit.dagger_drawn &&
        regiment && !regiment->panic && !IsWithdrawing(regiment->ai_action);
}

RegimentFireDirective ActiveFireDesignation(const RegimentState *regiment) {
    if (!regiment)
        return {};
    if (regiment->manual_fire_control)
        return regiment->fire_directive;
    if (regiment->staff_fire_target)
        return {RegimentFireMode::TargetRegiment, regiment->staff_fire_target};
    return {};
}

bool UsesDirectedFire(const UnitState &unit, const RegimentState *regiment) {
    return unit.control != ControlMode::PlayerControlled && regiment &&
           (regiment->fire_discipline != FireDiscipline::AtWill ||
            IsFireDesignation(ActiveFireDesignation(regiment).mode));
}

void NoteFireObstruction(RegimentFireStatus *status, RegimentFireStatus reason) {
    // Prefer the candidate that got furthest through the firing checks.
    if (status && reason > *status)
        *status = reason;
}

bool HoldsFormationPosition(const UnitState &unit) {
    return unit.alive && unit.control == ControlMode::FormationControlled &&
           !unit.skirmisher && !unit.skirmisher_returning;
}

constexpr uint64_t PhaseKeyMultiplier = 0x9e3779b97f4a7c15ull;

uint32_t CohortPhase(uint64_t figure_key, RegimentId regiment, uint32_t cohorts) {
    if (!cohorts)
        return 0;
    uint64_t x = figure_key ^ (regiment.value * PhaseKeyMultiplier);
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    x ^= x >> 31;
    return uint32_t(x % cohorts);
}

// Palaepaphos originally assigned posts starting at 49. The editable roster now
// extends past that ID. Keep the garrison's firing and reaction schedule tied to
// post order, while its real IDs remain disjoint from all selectable companies.
struct GarrisonPhases {
    RegimentId first{};
    explicit GarrisonPhases(const World &world) {
        const auto &s = world.scenario;
        if (!s.fortress || s.fortress->castle_town || !ActivePalaepaphosCourt(*s.fortress, s.obstacles))
            return;
        for (const auto &post : s.regiments)
            if (post.wall_detachment) {
                first = post.id;
                break;
            }
    }
    RegimentId key(const UnitState &unit, const RegimentState *regiment) const {
        if (first && regiment && regiment->wall_detachment && unit.regiment.value >= first.value)
            return RegimentId{49 + (unit.regiment.value - first.value)};
        return unit.regiment;
    }
};

bool RangedReadyThisTick(const World &world, const UnitState &unit, Tick ready, RegimentId phase) {
    if (unit.control == ControlMode::PlayerControlled)
        return true;
    if (unit.kneeling_fire_tick && unit.kneeling_fire_tick == world.tick)
        return true;
    if (unit.platform == BattlePlatform::FieldGun) {
        const auto *battery = FindRegiment(world, unit.regiment);
        if (battery && battery->units.size() > 1) {
            // A common reload deadline still grants each gun its own firing opportunity.
            // Spread neighboring pieces across the cycle and vary the phase between batteries.
            constexpr uint32_t BatteryCycle = 16;
            const auto offset = RangedPhase({}, unit.regiment, BatteryCycle);
            return world.tick % BatteryCycle == (offset + 3 * unit.slot_index) % BatteryCycle;
        }
    }
    // Exact cooldown completion preserves cadence even for non-divisible periods.
    // Idle retries/first acquisition use a stable phase, never a global volley barrier.
    if (ready != 0 && ready == world.tick)
        return true;
    const auto configured = world.scenario.rules.ranged_cohorts;
    const auto cohorts = world.scenario.rules.adaptive_battle && unit.platform == BattlePlatform::FieldGun
        ? std::max(configured, 12u) : configured;
    return world.tick % cohorts == RangedPhase(unit.id, phase, cohorts);
}

bool CanFireFromRank(const World &world, const UnitState &unit, const RegimentState *regiment) {
    if (regiment && !unit.skirmisher) {
        if (regiment->formation.shape == FormationShape::Testudo)
            return false;
        if (HasOutwardRanks(regiment->formation.shape) && unit.platform == BattlePlatform::None)
            return IsFormationFrontRank(*regiment, unit) && IsAtFormationPost(*regiment, unit) &&
                   regiment->waypoint >= regiment->route.size();
        if (regiment->formation.shape == FormationShape::OpenOrder && UsesGunpowder(unit.ranged_weapon))
            return IsAtFormationPost(*regiment, unit) && regiment->waypoint >= regiment->route.size();
        if (world.scenario.fortress && HasStaggeredRanks(regiment->formation.shape) &&
            unit.control == ControlMode::FormationControlled && unit.troop != UnitTroop::Mounted &&
            (unit.ranged_weapon == RangedWeapon::Bow || unit.ranged_weapon == RangedWeapon::Crossbow))
            return IsAtFormationPost(*regiment, unit) && regiment->waypoint >= regiment->route.size();
        if (regiment->formation.shape == FormationShape::Rectangle &&
            regiment->rank_layout != RankPriority::Automatic &&
            unit.control != ControlMode::PlayerControlled && !IsAtFormationPost(*regiment, unit))
            return false;
    }
    if (!regiment || !world.scenario.rules.regiment_tactics || !world.scenario.rules.linear_infantry ||
        unit.ranged_weapon != RangedWeapon::Musket || unit.platform != BattlePlatform::None ||
        unit.troop == UnitTroop::Mounted)
        return true;
    if (unit.skirmisher && !unit.skirmisher_returning)
        return true;
    if (unit.skirmisher_returning || regiment->waypoint < regiment->route.size() ||
        !IsFormationFrontRank(*regiment, unit))
        return false;
    if (IsLinearFiringLine(*regiment))
        return Distance(Ground(unit.pose.position), Ground(unit.slot.position)) <=
               .45f * regiment->formation.spacing_m;

    // A compact rectangle can defend its post when held there. Advancing
    // columns still need a full line before the officer can halt to fire.
    if (regiment->formation.shape != FormationShape::Rectangle ||
        !IsHistoricalInfantryMusket(world, unit) || regiment->following_officer ||
        (regiment->ai_action != OrderType::Hold && regiment->ai_action != OrderType::HoldLine))
        return false;
    const auto &order = regiment->order;
    return (!order || order->status != OrderStatus::Active ||
            order->type == OrderType::Hold || order->type == OrderType::HoldLine) &&
           IsAtFormationPost(*regiment, unit);
}

bool IsSiegeLizard(const World &world, const UnitState &unit) {
    const auto *carrier = unit.platform == BattlePlatform::Catapult ? FindRegiment(world, unit.regiment) : nullptr;
    return carrier && carrier->autonomous_single_figure;
}

float CatapultMinimumRange(const World &world, const UnitState &unit) {
    return IsSiegeLizard(world, unit) ? 16.f : CatapultMinimumRangeM;
}

bool MeleeAltitudeSeparates(const World &world, const UnitState &attacker, const UnitState &defender) {
    if (std::abs(attacker.pose.position.z - defender.pose.position.z) <= 2.5f)
        return false;
    const auto *source = FindRegiment(world, attacker.regiment);
    const auto *target = FindRegiment(world, defender.regiment);
    return (source && source->flight_capable) || (target && target->flight_capable);
}

bool InControlledAttackArc(const UnitState &source, const UnitState &target, float aim_yaw) {
    const auto offset = Ground(target.pose.position - source.pose.position);
    return Dot(offset, Forward(aim_yaw)) >= Length(offset) * .5f;
}

bool ControlledMeleeFigure(const World &world, const UnitState &unit) {
    if (unit.control != ControlMode::PlayerControlled)
        return false;
    if (unit.dragon_body_wound_limit)
        return true;
    const auto *regiment = FindRegiment(world, unit.regiment);
    return regiment && !AttachedInfantry(*regiment) && IsIndependentMeleeFigure(world, unit);
}

bool ValidControlledMeleeTarget(const World &world, const UnitState &source, const UnitState &target,
                                float aim_yaw, const LocalMelee *contact, float weapon_range = 0.f) {
    const float range = weapon_range > 0.f ? weapon_range : source.weapon.range;
    return target.alive && UnitTeam(world, target) != UnitTeam(world, source) &&
           !IsTimeSuspended(world, target.regiment, target.id) &&
           InControlledAttackArc(source, target, aim_yaw) && !MeleeAltitudeSeparates(world, source, target) &&
           MeleeStrikeDistance(world, source, target) <=
               (contact ? contact->MeleeReach(source, target, range) : range) &&
           !MagicBlocksShot(world, source.pose.position, target.pose.position) &&
           (contact ? contact->CanStrike(source, target, range) :
                      FortressMeleePath(world, source.pose.position, target.pose.position));
}

const UnitState *ClosestControlledMeleeTarget(const World &world, const UnitState &source, float aim_yaw,
                                              const LocalMelee *contact, UnitId excluded = {}) {
    const UnitState *best = nullptr;
    std::pair<float, UnitId> best_rank;
    for (const auto &candidate : world.units) {
        const auto rank = std::pair{MeleeStrikeDistance(world, source, candidate), candidate.id};
        if (candidate.id != excluded && (!best || rank < best_rank) &&
            ValidControlledMeleeTarget(world, source, candidate, aim_yaw, contact)) {
            best = &candidate;
            best_rank = rank;
        }
    }
    return best;
}

const UnitState *PersonalStrikeTarget(const World &w, const UnitState &source, const PersonalStrikeIntent &strike,
                                     const LocalMelee &contact) {
    const auto *selected = FindUnit(w, strike.target);
    if (selected && ValidControlledMeleeTarget(w, source, *selected, strike.aim_yaw, &contact))
        return selected;
    if (strike.result == PersonalCombatResult::CounterStrike)
        return nullptr;
    return ClosestControlledMeleeTarget(w, source, strike.aim_yaw, &contact);
}

constexpr float SiegeArcCosine = .70710678f;
constexpr float InfantryArcCosine = .5735764f;

bool InProjectileArc(Vec3 offset, Vec3 forward, float distance, bool siege) {
    return Dot(forward, offset) + .00001f >= distance * (siege ? SiegeArcCosine : InfantryArcCosine);
}

std::pair<float, UnitId> ControlledProjectileTargetRank(const UnitState &target, Vec3 offset, Vec3 forward,
                                                       float distance, float range) {
    const float alignment = distance > .001f ? Dot(offset, forward) / distance : 1.f;
    return {1.f - alignment + .35f * distance / range, target.id};
}

bool CanReachSiegeSegment(const World &world, const UnitState &unit, uint32_t id, FireDiscipline discipline) {
    if (world.scenario.fortress && !world.scenario.fortress->castle_town && FortressOuterGateSegment(world) &&
        world.scenario.siege_segments[id - 1].kind == SiegeSegmentKind::Gate && !FortressOuterLineBreached(world))
        return false;
    const auto point = SiegeSegmentAimPoint(world, id);
    const float distance = ProjectileDistance(unit.pose.position, point);
    return distance >= CatapultMinimumRange(world, unit) && distance <= ProjectileRange(world, unit, point, discipline);
}

bool CanShiftFromMasonryToDefenders(const World &world) {
    // The ram opens the road into town, but infantry still need a breach into the keep.
    if (world.scenario.fortress && world.scenario.fortress->castle_town) {
        for (uint32_t id = 1; id <= world.siege_segments.size(); ++id)
            if (SiegeWallSectionCollapsed(world, id))
                return true;
        return false;
    }
    return std::ranges::any_of(world.siege_segments, [](const auto &part) { return !part.remaining_hits; });
}

uint32_t SelectSiegeTarget(const World &world, const UnitState &unit, const RegimentState &regiment) {
    if (!IsSiegeAttacker(world, regiment.team))
        return 0;
    if (SiegeSegmentIntact(world, regiment.siege_target))
        return CanReachSiegeSegment(world, unit, regiment.siege_target, regiment.fire_discipline)
            ? regiment.siege_target : 0;

    uint32_t best = 0;
    float nearest = MaxProjectileRange(world, unit, regiment.fire_discipline);
    bool best_reserved = true;
    const bool leave_gates_to_rams = FortressOuterGateSegment(world) != 0;
    for (uint32_t id = 1; id <= world.siege_segments.size(); ++id) {
        if (!SiegeSegmentIntact(world, id) || !CanReachSiegeSegment(world, unit, id, regiment.fire_discipline))
            continue;
        if (leave_gates_to_rams && world.scenario.siege_segments[id - 1].kind != SiegeSegmentKind::Wall)
            continue; // Leave both sets of doors to the ram crews. Explicit fire orders are handled above.
        const float gap = ProjectileDistance(unit.pose.position, SiegeSegmentAimPoint(world, id));
        const bool reserved = std::ranges::any_of(world.siege_equipment, [&](const SiegeEquipmentState &equipment) {
            return equipment.kind == SiegeEquipmentKind::Ladder && equipment.siege_segment == id &&
                equipment.phase != SiegeEquipmentPhase::Parked;
        });
        if (!best || reserved < best_reserved || (reserved == best_reserved && gap < nearest)) {
            nearest = gap;
            best = id;
            best_reserved = reserved;
        }
    }
    return best;
}

bool ElevatedWallBow(const UnitState &unit, const RegimentState *regiment) {
    return regiment && regiment->wall_detachment && unit.archer && unit.ranged_weapon == RangedWeapon::Bow;
}

bool IsWallThrower(const World &world, const UnitState &unit) {
    return unit.platform == BattlePlatform::None && unit.troop != UnitTroop::Mounted &&
           unit.ranged_weapon == RangedWeapon::Javelin && !world.siege_segments.empty();
}

bool FiresUpToWallPost(const World &world, const UnitState &shooter, const UnitState &target) {
    if (world.siege_segments.empty() || target.pose.position.z - shooter.pose.position.z <= 1.f ||
        (shooter.ranged_weapon != RangedWeapon::Bow && !IsWallThrower(world, shooter)))
        return false;
    const auto *post = FindRegiment(world, target.regiment);
    return post && post->wall_detachment;
}

bool UsesFortressArrowSupply(const World &world, const UnitState &unit) {
    if (unit.archer && IsSiegeTowerArcher(world, unit.id))
        return true;
    const auto &fort = world.scenario.fortress;
    if (!fort || !UsesFootBow(unit))
        return false;
    const auto *post = FindRegiment(world, unit.regiment);
    if (!post || !post->wall_detachment || post->team != fort->defending_team)
        return false;
    const auto point = unit.pose.position;
    const float z = point.z - fort->center.z;
    if (z + .18f <= fort->walk_height)
        return false;
    const float tower_gap = std::min(std::abs(z - MarchFortressTowerWalkHeight(*fort)),
                                     std::abs(z - MarchFortressGateWalkHeight(*fort)));
    if (tower_gap <= .18f && tower_gap < std::abs(z - fort->walk_height) &&
        FortressDeckMeleePath(world, point, point))
        return true;
    const float scale = fort->wall_half_thickness / .8f;
    for (const auto &deck : MarchAuxiliaryFortressDecks(*fort)) {
        using Kind = MarchFortressDeckKind;
        if (deck.kind == Kind::Rampart || deck.kind == Kind::Passage ||
            std::abs(z - deck.center.z * scale) > .18f)
            continue;
        const auto offset = Ground(point - deck.center * scale);
        if (deck.kind == Kind::RoundTower ? Length(offset) <= deck.half_extent.x * scale :
            std::abs(offset.x) <= deck.half_extent.x * scale && std::abs(offset.y) <= deck.half_extent.y * scale)
            return true;
    }
    return false;
}

bool DaykanWallPostCanPivot(const World &world, const UnitState &unit, const RegimentState *post) {
    return unit.archer && IsDaykanWallPost(world, unit, post);
}

float FortificationFireHeight(const World &world, Vec3 point) {
    const auto &fort = world.scenario.fortress;
    constexpr float DeckToleranceM = .18f;
    if (!fort || point.z - fort->center.z <= DeckToleranceM)
        return 0.f;
    constexpr float WallFireHeightM = 6.f;
    constexpr float RoofFireHeightM = 12.f;
    for (const auto &tower : world.siege_towers) {
        const float roof_z = SiegeTowerRoofM * SiegeTowerBridgeElevation(*fort, tower) / SiegeTowerBridgeHeightM;
        if (tower.phase == SiegeTowerPhase::Destroyed || std::abs(point.z - roof_z) > DeckToleranceM)
            continue;
        // The last two passenger seats are roof stations. Boarders and crew on lower decks do not qualify.
        for (const UnitId id : std::span(tower.passengers).last<2>()) {
            const auto *archer = id ? FindUnit(world, id) : nullptr;
            if (archer && archer->alive && archer->archer && archer->pose.position == point)
                return RoofFireHeightM;
        }
    }
    if (!FortressDeckMeleePath(world, point, point))
        return 0.f;
    const float z = point.z - fort->center.z;
    const float tower_gap = std::min(std::abs(z - MarchFortressTowerWalkHeight(*fort)),
                                     std::abs(z - MarchFortressGateWalkHeight(*fort)));
    if (tower_gap <= DeckToleranceM && tower_gap < std::abs(z - fort->walk_height))
        return RoofFireHeightM;
    const float scale = fort->wall_half_thickness / .8f;
    for (const auto &deck : MarchAuxiliaryFortressDecks(*fort)) {
        using Kind = MarchFortressDeckKind;
        if (deck.kind == Kind::Rampart || deck.kind == Kind::Passage ||
            std::abs(z - deck.center.z * scale) > DeckToleranceM)
            continue;
        const auto offset = Ground(point - deck.center * scale);
        if (deck.kind == Kind::RoundTower ? Length(offset) <= deck.half_extent.x * scale :
            std::abs(offset.x) <= deck.half_extent.x * scale && std::abs(offset.y) <= deck.half_extent.y * scale)
            return RoofFireHeightM;
    }
    return WallFireHeightM;
}

float RangedRangePenalty(const World &w, const UnitState &unit) {
    return MagicModifiers(w, unit.regiment, unit.id).ranged_range_penalty_m;
}

bool HasGhostArrows(const World &w, const UnitState &unit) {
    return (unit.ranged_weapon == RangedWeapon::Bow || unit.ranged_weapon == RangedWeapon::Crossbow ||
            (unit.archer && unit.ranged_weapon == RangedWeapon::None)) &&
           MagicModifiers(w, unit.regiment, unit.id).time_ghost_arrows;
}

TerrainShot GhostArrowTerrainShot(Vec3 from, Vec3 to, std::span<const Obstacle> cover, bool close) {
    if (!close)
        return EvaluateTerrainShot(from, to, cover);
    TerrainShot result;
    for (const auto &area : cover) {
        // Low scenery still exposes the target. Solid barriers and woods block sight.
        if (area.feature == TerrainFeature::StoneWall || area.feature == TerrainFeature::Hedge)
            continue;
        const auto shot = EvaluateTerrainShot(from, to, std::span(&area, 1));
        if (shot.blocked)
            return shot;
        result.shooting_modifier = std::min(result.shooting_modifier, shot.shooting_modifier);
    }
    return result;
}

float FiringSectorYaw(const World &world, const UnitState &shooter, const RegimentState *regiment) {
    // Keep the post's firing sector stable while the soldier or engine pivots.
    return IsFortressBallista(world, shooter, regiment) ? regiment->pose.yaw :
        DaykanWallPostCanPivot(world, shooter, regiment) ? shooter.slot.yaw : shooter.pose.yaw;
}

ManualFieldGunStatus FieldGunTargetGeometry(const World &world, const UnitState &gun, const UnitState &target) {
    if (!ArtilleryCanTarget(world, gun, target))
        return ManualFieldGunStatus::NoTarget;
    const auto delta = Ground(target.pose.position) - Ground(gun.pose.position);
    const float distance = Length(delta);
    if (!(distance <= ProjectileRange(world, gun, target.pose.position)))
        return ManualFieldGunStatus::OutOfRange;
    if (!(Dot(Forward(gun.pose.yaw), delta) >= distance * SiegeArcCosine))
        return ManualFieldGunStatus::OutsideSector;
    return ManualFieldGunStatus::Ready;
}

Tick ProjectileFlightTicks(float distance, float speed, bool canister) {
    return canister ? 1 : Tick(std::max(1.0, std::ceil(double(distance) / speed / .05)));
}

std::vector<Obstacle> ProjectileCover(const World &world) {
    std::vector<Obstacle> cover;
    for (const auto &obstacle : world.scenario.obstacles)
        if (obstacle.blocks_projectiles || obstacle.feature == TerrainFeature::RedoubtRamp ||
            (world.scenario.rules.regiment_tactics && obstacle.feature != TerrainFeature::Barrier))
            cover.push_back(obstacle);
    return cover;
}

float Roll(uint64_t seed, Tick tick, UnitId unit, uint64_t salt = 0) {
    uint64_t x = seed ^ (tick * 0x9e3779b97f4a7c15ull) ^ (unit.value * 0xbf58476d1ce4e5b9ull) ^
                 0x4152524f57ull ^ salt;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    x ^= x >> 31;
    return float(x >> 40) * (1.f / 16777216.f);
}
void Emit(World &w, EventKind kind, UnitId source, UnitId target, RegimentId reg, float amount,
          std::string reason, EventId cause = {}, AttackAspect aspect = AttackAspect::Front,
          bool projectile = false) {
    BattleEvent e{{w.next_event_id++}, w.tick + 1, kind, source, target, reg, amount,
                  std::move(reason)};
    e.cause = cause;
    e.aspect = aspect;
    e.projectile = projectile;
    w.events.push_back(std::move(e));
    ++w.combat_events;
}

std::string MeleeReason(std::string_view action, AttackAspect aspect) {
    const char *direction = aspect == AttackAspect::Front ? "front" :
                            aspect == AttackAspect::Flank ? "flank" : "rear";
    return std::string(action) + " (" + direction + ")";
}

float AttackStrength(const RegimentState *regiment) {
    if (!regiment)
        return 1.f;
    return (.8f + .2f * regiment->cohesion) * (regiment->disordered ? .9f : 1.f);
}

bool SteadySpearFront(const RegimentState *line, const UnitState &rider, const UnitState &spear,
                      AttackAspect aspect) {
    return line && rider.troop == UnitTroop::Mounted && rider.platform == BattlePlatform::None &&
        spear.troop == UnitTroop::Spearman && spear.platform == BattlePlatform::None &&
        aspect == AttackAspect::Front && line->formation.shape == FormationShape::Rectangle &&
        line->formation.columns >= 2 && line->units.size() >= 2 * line->formation.columns &&
        line->formation.slot_stagger < .30f && !line->panic && !line->disordered && line->cohesion >= .65f &&
        IsFormationFrontRank(*line, spear) && IsAtFormationPost(*line, spear);
}

constexpr std::string_view ChariotScythe = "chariot scythe";
constexpr float MaxChargePace = 1.45f;

bool RoutForfeitsMeleeDefense(const World &world, const UnitState &target) {
    const auto *regiment = FindRegiment(world, target.regiment);
    return regiment && regiment->panic;
}

float MountedChargePace(const LocalMelee *contact, const RegimentState &regiment, const UnitState &unit) {
    return contact && (IsHorseCavalry(unit) || IsElephant(unit.platform))
        ? contact->ChargePace(unit, regiment).value_or(1.f) : 1.f;
}

float MeleeDamage(const World &world, const UnitState &attacker, const UnitState &defender,
                  const WeaponSpec &weapon, AttackAspect aspect, bool charge, bool pursuit,
                  bool defended_square, float pace) {
    if (pursuit && defender.bansrot == BansrotProfile::None)
        return defender.health;
    const float magic_power = 1.f + .10f * float(MagicMeleePower(world, attacker.regiment,attacker.id));
    const auto *attacking = FindRegiment(world, attacker.regiment);
    float attack = weapon.damage * AttackStrength(attacking) * magic_power;
    if (attacking && !attacking->panic && attacking->hero.push_until > world.tick)
        attack *= 1.15f;
    float guard = defender.armour;
    const auto *regiment = FindRegiment(world, defender.regiment);
    // Once the charge is spent, grounded melee infantry can contest the rider's reach.
    if (!charge && IsHorseCavalry(attacker) && defender.troop != UnitTroop::Mounted &&
        defender.platform == BattlePlatform::None && !defender.archer && defender.weapon.damage > 0.f &&
        (!regiment || !regiment->panic) && CavalryImpactGrounded(world, attacker, defender))
        attack *= .60f;
    const auto reach_advantage = [&](const UnitState &rider, const UnitState &grounded) {
        if (rider.pose.position.z != FlightHeight(FlightAltitude::Low) || grounded.pose.position.z != 0.f)
            return false;
        const auto *riders = FindRegiment(world, rider.regiment);
        return riders && UsesPegasusMelee(world, *riders);
    };
    if (reach_advantage(attacker, defender))
        attack *= 1.15f;
    else if (reach_advantage(defender, attacker))
        attack *= .85f;
    if (regiment) {
        guard *= .75f + .25f * regiment->cohesion;
        if (regiment->disordered || IsDeploying(world, *regiment))
            guard *= .85f;
        if (regiment->formation.shape == FormationShape::Circle && !regiment->panic &&
            !regiment->disordered && aspect == AttackAspect::Front &&
            IsAtFormationPost(*regiment, defender))
            attack *= .87f;
    }
    if (aspect == AttackAspect::Flank) {
        attack *= 1.08f;
        guard *= .8f;
    } else if (aspect == AttackAspect::Rear) {
        attack *= 1.18f;
        guard *= .55f;
    }
    if (defended_square && !charge)
        attack *= .85f;
    // A dagger has little leverage while facing the reach of a spear.
    if (aspect == AttackAspect::Front && attacker.archer && attacker.ranged_weapon == RangedWeapon::Bow &&
        attacker.troop != UnitTroop::Mounted && attacker.platform == BattlePlatform::None &&
        defender.troop == UnitTroop::Spearman && defender.platform == BattlePlatform::None)
        attack *= .6f;
    if (charge) {
        const float speed_scale = std::lerp(.62f, 1.30f, pace / MaxChargePace);
        if (SteadySpearFront(regiment, attacker, defender, aspect))
            attack *= regiment->braced ? .28f : 1.12f;
        else if (defended_square || (regiment && regiment->braced && aspect == AttackAspect::Front &&
            (regiment->formation.shape != FormationShape::Square || IsAtFormationPost(*regiment, defender))))
            attack *= .65f;
        else if (attacker.platform == BattlePlatform::IndianElephant)
            attack *= 1.f + 2.32f * speed_scale;
        else if (attacker.platform == BattlePlatform::AfricanElephant)
            attack *= 1.f + 1.98f * speed_scale;
        else if (attacker.platform == BattlePlatform::ScythedChariot)
            attack *= 2.1f;
        else {
            const auto *formation = FindRegiment(world, attacker.regiment);
            const float readiness = formation ? (.8f + .2f * formation->cohesion) *
                                                  (1.f - .2f * formation->fatigue) : 1.f;
            float momentum = HorseCavalryTuning(attacker).charge_momentum;
            if (formation && formation->formation.shape == FormationShape::Wedge && formation->cohesion >= .8f)
                momentum *= IsFormedHeavyWedge(*formation, attacker) ? 1.55f : 1.12f;
            if (regiment && defender.troop != UnitTroop::Mounted && defender.platform == BattlePlatform::None &&
                (HasStaggeredRanks(regiment->formation.shape) || regiment->loose_skirmish ||
                 regiment->disordered || regiment->cohesion < .55f || regiment->formation.slot_stagger >= .5f ||
                 regiment->units.size() * 3 < regiment->slots.size() * 2))
                momentum *= 1.65f;
            attack *= 1.f + momentum * readiness * speed_scale;
        }
    }
    if (defender.bansrot != BansrotProfile::None) {
        if (EffectiveMonsterKind(attacker) == MonsterKind::Dragon)
            return DragonDamage(attack, defender);
        if (charge && attacker.royal_heavy_knight && pace >= 1.f)
            return std::max(0.f, 3.5f * attack - .25f * defender.armour);
        return 0.f;
    }
    return std::max(0.f, attack - guard);
}

struct RangedAim {
    const UnitState *target{};
    const UnitState *friendly{};
    bool contested{}, intercepted{}, arced{};
    int cover_modifier{};
    bool bow_loft{};
    float hit_chance{};
    bool impossible{};
};

unsigned BallistaRangeBand(float distance) {
    return distance <= 10.f * ProjectileRangeScale ? 0 : distance <= 20.f * ProjectileRangeScale ? 1 : 2;
}

constexpr float SmokeAccuracy = .55f;

struct MarksmanBallistics {
    float range_retention{};
    float armour_scale{1.f};
    float damage_scale{1.f};
};

MarksmanBallistics MarksmanProfile(const UnitState &unit) {
    if (IsSiegeEngine(unit.platform))
        return {};
    switch (unit.ranged_weapon) {
    case RangedWeapon::None:
        return unit.archer ? MarksmanBallistics{.85f} : MarksmanBallistics{};
    case RangedWeapon::Bow:
        return {.85f, 1.f, unit.d20 ? 1.85f : 1.50f};
    case RangedWeapon::Crossbow:
        return {.95f, .78f, 1.25f};
    case RangedWeapon::Sling:
        return {.67f, 1.f, 1.55f};
    case RangedWeapon::Javelin:
        return {.50f, .90f, 1.30f};
    case RangedWeapon::Gunpowder:
        return {.65f, .80f, 1.12f};
    case RangedWeapon::Musket:
        if (unit.troop == UnitTroop::Mounted)
            return {.60f, .75f, 1.10f};
        return {.80f, .75f, unit.ranged_attack ? 1.f : 1.12f};
    case RangedWeapon::Arcane:
        return {};
    }
    return {};
}

bool ParticipatesInCombat(const World &world, const UnitState &unit, bool tower_archer) {
    return unit.alive && !IsTimeSuspended(world, unit.regiment, unit.id) &&
        (tower_archer || !IsSiegeEquipmentCrew(world, unit.id));
}

bool ReceivesPresenceAccuracy(const UnitState &shooter, const RegimentState &regiment) {
    return !regiment.panic && shooter.control == ControlMode::FormationControlled &&
        shooter.platform == BattlePlatform::None && shooter.ranged_weapon != RangedWeapon::Arcane;
}

float RangedHitChance(const World &world, const UnitState &shooter, const UnitState &target,
                      const RangedAim &aim, float distance, float range, bool aimed_fire,
                      const OfficerPresence &presence) {
    const float skill = shooter.platform == BattlePlatform::Ballista ? 1.f : shooter.archer_skill;
    if (skill <= 0.f || !ArtilleryCanTarget(world, shooter, target))
        return 0.f;
    const auto spell_mods = MagicModifiers(world, shooter.regiment, shooter.id);
    const int protection = MagicModifiers(world, target.regiment, target.id).ranged_defense +
        (IsAirbornePegasus(world, target) ? 2 : 0);
    if (shooter.d20 && target.d20 && 20 + shooter.d20->attack_bonus + spell_mods.attack <
        target.d20->defense + MagicDefense(world, target.regiment, target.id) + protection)
        return 0.f;
    const auto *post = FindRegiment(world, shooter.regiment);
    const bool siege = IsSiegeEngine(shooter.platform);
    const bool wall_bow = ElevatedWallBow(shooter, post);
    const bool tactics = world.scenario.rules.regiment_tactics;
    const auto *regiment = (tactics || siege || wall_bow || UsesDirectedFire(shooter, post)) ? post : nullptr;
    const auto &weapon = FiringWeapon(shooter);
    const int wind_protection = shooter.d20 && target.d20 ? 0 : protection;
    float accuracy = std::clamp(weapon.base_accuracy * AttackStrength(regiment) +
                                .05f * float(spell_mods.ranged_accuracy - wind_protection), 0.f, 1.f);
    if (shooter.platform == BattlePlatform::Ballista) {
        constexpr float scale[]{1.f, 10.f / 14.f, 8.f / 14.f};
        accuracy *= scale[BallistaRangeBand(distance)];
    }
    if (aim.contested)
        accuracy *= .8f;
    if (aim.arced && !spell_mods.time_ghost_arrows)
        accuracy *= aim.bow_loft ? .88f : .80f;
    if (tactics && target.skirmisher)
        accuracy *= .82f;
    if (target.skirmisher && target.ranged_weapon == RangedWeapon::Musket &&
        std::ranges::any_of(world.scenario.skirmisher_cover, [&](const SceneryCover &cover) {
            return cover.Shelters(target.pose.position, shooter.pose.position);
        }))
        accuracy *= .75f;
    if (aimed_fire) {
        accuracy = std::max(0.f, accuracy + .1f * aim.cover_modifier);
        if (SmokeObscures(world, shooter.pose.position, target.pose.position))
            accuracy *= SmokeAccuracy;
    }
    const float fall = shooter.pose.position.z - target.pose.position.z;
    if (!world.siege_segments.empty() && fall < -1.f) {
        const auto *defense = FindRegiment(world, target.regiment);
        if (defense && defense->wall_detachment)
            accuracy *= FiresUpToWallPost(world, shooter, target) ? .72f : .55f;
    }
    if (wall_bow)
        accuracy *= 1.f + .04f * std::clamp(fall, 0.f, 5.f);
    if (siege)
        return accuracy * skill;
    if (range <= 0.f || distance >= range)
        return 0.f;
    // A wide breath holds its accuracy in the near half of its range, then falls
    // away to zero at the same range limit as other projectiles.
    if (IsDragonBreath(shooter))
        return HitProbability(accuracy, skill, std::max(0.f, 2.f * distance - range), range);
    // Keep the hard range limit. Each weapon recovers a fraction of the linear
    // accuracy loss in between, and mundane weapons retain a small miss chance.
    const float fraction = distance / range;
    const float retention = MarksmanProfile(shooter).range_retention;
    float chance = HitProbability(accuracy * (1.f + retention * fraction), skill, distance, range);
    if (presence.strength > 0.f && post && post->id == presence.regiment && ReceivesPresenceAccuracy(shooter, *post))
        chance = std::min(1.f, chance * (1.f + presence.RangedAccuracy()));
    return retention > 0.f ? std::min(chance, .98f) : chance;
}

float EnchantedProjectileRange(const World &world, const UnitState &shooter, FireDiscipline discipline) {
    const float bonus = 2.f * float(MagicModifiers(world, shooter.regiment, shooter.id).ranged_range_steps);
    const float range = IsSiegeLizard(world, shooter) ? FiringWeapon(shooter).range : BaseProjectileRange(shooter);
    return std::max(0.f, range * (discipline == FireDiscipline::Conserve ? .5f : 1.f) +
        bonus - RangedRangePenalty(world, shooter));
}

class TacticalArchery {
    struct ShotUnit {
        std::optional<bool> in_contact;
        std::optional<float> fire_height;
    };

    const World &world_;
    const LocalMelee &contact_;
    std::span<const Obstacle> cover_;
    OfficerPresence presence_;
    std::optional<FinalGroundIndex> owned_geometry_;
    const SpatialIndex &index_;
    std::span<const int32_t> teams_;
    float max_radius_{};
    std::optional<float> max_neighbor_spacing_;
    std::vector<ShotUnit> owned_units_;
    std::span<ShotUnit> units_;
    std::vector<std::array<const UnitState *, 2>> formation_neighbors_;
    std::vector<size_t> candidates_, lane_, contact_allies_;
    using TargetRank = std::tuple<bool, int, float, size_t>;
    std::vector<TargetRank> artillery_targets_;

    struct FrontFile {
        const UnitState *shooter{};
        std::optional<RangedAim> aim;
    };
    std::vector<std::vector<FrontFile>> fronts_;
    std::vector<std::vector<const UnitState *>> occupied_ranks_;

    const UnitState *OffsetRankTarget(const UnitState &selected, Vec3 offset) {
        const auto *enemy = FindRegiment(world_, selected.regiment);
        if (!enemy || enemy->formation.shape != FormationShape::Rectangle || enemy->loose_skirmish ||
            enemy->panic || !IsAtFormationPost(*enemy, selected) || enemy->formation.columns < 2)
            return nullptr;
        const auto forward = Forward(enemy->pose.yaw);
        const Vec3 right{-forward.y, forward.x, 0.f};
        const float spacing = enemy->formation.spacing_m;
        const int displacement = int(std::round(std::clamp(Dot(offset, right) / spacing, -2.f, 2.f)));
        const auto columns = enemy->formation.columns;
        const int file = int(selected.slot_index % columns) + displacement;
        if (!displacement || file < 0 || uint32_t(file) >= columns)
            return nullptr;
        const auto slot = selected.slot_index - selected.slot_index % columns + uint32_t(file);
        if (slot >= enemy->slots.size())
            return nullptr;

        if (occupied_ranks_.empty())
            occupied_ranks_.resize(world_.regiments.size());
        auto &slots = occupied_ranks_[size_t(enemy - world_.regiments.data())];
        if (slots.empty()) {
            slots.resize(enemy->slots.size());
            for (const auto id : enemy->units)
                if (const auto *member = FindUnit(world_, id); member && IsAtFormationPost(*enemy, *member))
                    slots[member->slot_index] = member;
        }
        const auto *candidate = slots[slot];
        return candidate && !candidate->d20 ? candidate : nullptr;
    }

    float FireHeight(const UnitState &unit) {
        auto &height = units_[UnitIndex(unit)].fire_height;
        if (!height)
            height = FortificationFireHeight(world_, unit.pose.position);
        return *height;
    }

    float RangeAt(const UnitState &shooter, const UnitState &target, FireDiscipline discipline) {
        const float base = EnchantedProjectileRange(world_, shooter, discipline);
        return world_.scenario.fortress && shooter.pose.position.z > target.pose.position.z
            ? base + std::max(0.f, FireHeight(shooter) - FireHeight(target)) : base;
    }

    size_t UnitIndex(const UnitState &unit) const {
        return size_t(&unit - world_.units.data());
    }

    bool ClearShot(Vec3 from, Vec3 to) const {
        // The existing lofting rule clears friendly ranks. It models no terrain
        // trajectory, so a crest must be visible for both shot types.
        return !EvaluateTerrainShot(from, to, cover_).blocked &&
               FortressAllowsShot(world_, from, to) &&
               (!world_.scenario.hill || HillHasLineOfSight(*world_.scenario.hill, from, to));
    }

    float BodyRadius(const UnitState &unit) const {
        return contact_.BodyRadius(unit);
    }

    float LinkOccupiedNeighbors() {
        if (max_neighbor_spacing_)
            return *max_neighbor_spacing_;
        formation_neighbors_.resize(world_.units.size());
        float max_spacing = 0.f;
        std::vector<const UnitState *> rank_members;
        for (const auto &regiment : world_.regiments) {
            const auto columns = regiment.formation.columns;
            if (!columns || regiment.loose_skirmish || HasStaggeredRanks(regiment.formation.shape) ||
                regiment.panic || regiment.units.size() < 2)
                continue;
            rank_members.assign(regiment.slots.size(), nullptr);
            for (const auto id : regiment.units)
                if (const auto *figure = FindUnit(world_, id); figure && figure->platform == BattlePlatform::None &&
                    HoldsFormationPosition(*figure) && figure->slot_index < rank_members.size())
                    rank_members[figure->slot_index] = figure;
            const auto shape = regiment.formation.shape;
            const bool grid = shape == FormationShape::Rectangle || shape == FormationShape::Testudo;
            for (size_t slot = 0; slot < rank_members.size(); ++slot) {
                const auto *figure = rank_members[slot];
                if (!figure)
                    continue;
                const auto link = [&](size_t other_slot, size_t direction) {
                    if (other_slot >= rank_members.size() || !rank_members[other_slot])
                        return;
                    const auto *neighbor = rank_members[other_slot];
                    // A marching rank can trail its slots and still occupy the lane.
                    const float spacing = Distance(Ground(figure->pose.position), Ground(neighbor->pose.position));
                    if (spacing <= 1.4f * regiment.formation.spacing_m) {
                        formation_neighbors_[UnitIndex(*figure)][direction] = neighbor;
                        max_spacing = std::max(max_spacing, spacing);
                    }
                };
                if (!grid || (slot + 1) % columns != 0)
                    link(slot + 1, 0);
                if (grid)
                    link(slot + columns, 1);
            }
        }
        max_neighbor_spacing_ = max_spacing;
        return max_spacing;
    }

    bool CrossesOccupiedFrontage(Vec3 from, Vec3 line, float length_squared, Vec3 left, Vec3 right,
                                 float target_height) const {
        const auto a = Ground(left - from);
        const auto b = Ground(right - from);
        const float side_a = line.x * a.y - line.y * a.x;
        const float side_b = line.x * b.y - line.y * b.x;
        if ((side_a < 0.f) == (side_b < 0.f))
            return false;
        const float rank_fraction = side_a / (side_a - side_b);
        const float along = Dot(line, a + (b - a) * rank_fraction);
        if (along <= 0.f || along >= length_squared)
            return false;
        if (std::max(from.z, target_height) >= 5.f) {
            const float shot_height = std::lerp(from.z, target_height, along / length_squared) + 1.4f;
            const float rank_height = std::lerp(left.z, right.z, rank_fraction);
            return shot_height >= rank_height && shot_height <= rank_height + 1.8f;
        }
        return true;
    }

    bool CrossesFormationFrontage(Vec3 from, Vec3 line, float length_squared, const UnitState &member,
                                  float target_height) const {
        return !formation_neighbors_.empty() &&
            std::ranges::any_of(formation_neighbors_[UnitIndex(member)], [&](const auto *neighbor) {
            return neighbor && CrossesOccupiedFrontage(from, line, length_squared,
                                                       member.pose.position, neighbor->pose.position, target_height);
        });
    }

    bool InContact(const UnitState &unit) {
        auto &cached = units_[UnitIndex(unit)].in_contact;
        if (!cached)
            cached = unit.regiment && !contact_.RangedTargetAllowed(unit, true);
        return *cached;
    }

    bool FriendlyContact(const UnitState &friendly, const UnitState &target) const {
        const auto reach = [](const UnitState &unit) {
            return unit.archer ? DaggerWeapon(unit).range : unit.weapon.range;
        };
        const float range = std::min(4.f, std::max(reach(friendly), reach(target)));
        return Distance(friendly.pose.position, target.pose.position) <= range &&
               UnitTerrainLimit(world_, friendly.pose.position, target.pose.position, .002f) >= 1.f;
    }

    const UnitState *NearbyFriendly(const UnitState &shooter, const UnitState &target,
                                    int32_t team) {
        index_.QueryRadiusPayloadsInto(Ground(target.pose.position), 4.f, contact_allies_);
        const UnitState *best = nullptr;
        float best_distance = 4.f;
        for (auto index : contact_allies_) {
            const auto &friendly = world_.units[index];
            if (friendly.id == shooter.id || teams_[index] != team ||
                !FriendlyContact(friendly, target) ||
                ProjectileDistance(shooter.pose.position, friendly.pose.position) > RangeAt(shooter, friendly, FireDiscipline::AtWill) ||
                !ClearShot(shooter.pose.position, friendly.pose.position))
                continue;
            const float distance = Distance(friendly.pose.position, target.pose.position);
            if (!best || distance < best_distance) {
                best = &friendly;
                best_distance = distance;
            }
        }
        return best;
    }

    FireLaneMask AssessLane(const UnitState &shooter, Vec3 point, const UnitState *target,
                            int32_t team, RangedAim &aim, const UnitState **last_frontage = nullptr,
                            bool require_safe = false, RegimentFireStatus *obstruction = nullptr) {
        const bool siege = IsSiegeEngine(shooter.platform);
        const bool catapult = shooter.platform == BattlePlatform::Catapult;
        const bool musket = IsMusket(shooter);
        const bool tactical_contact = world_.scenario.rules.local_melee || world_.scenario.rules.regiment_tactics;
        const bool contested = target && (!siege || tactical_contact) && InContact(*target);
        if (contested && (require_safe || siege || musket || !world_.scenario.rules.risky_volley)) {
            NoteFireObstruction(obstruction, RegimentFireStatus::MeleeObstruction);
            return FireLaneMask::Melee;
        }
        const Vec3 from = Ground(shooter.pose.position);
        const Vec3 line = Ground(point) - from;
        const float length_squared = Dot(line, line);
        const float length = std::sqrt(length_squared);
        if (catapult && length < CatapultMinimumRange(world_, shooter)) {
            NoteFireObstruction(obstruction, RegimentFireStatus::OutOfRange);
            return FireLaneMask::Terrain;
        }
        const auto *post = world_.scenario.fortress ? FindRegiment(world_, shooter.regiment) : nullptr;
        if (!InProjectileArc(line, Forward(FiringSectorYaw(world_, shooter, post)), length, siege) &&
            !IsSiegeTowerArcher(world_, shooter.id) &&
            !(target && DaykanWallPostCanPivot(world_, shooter, post) &&
              FortressDeckMeleePath(world_, shooter.pose.position, point))) {
            NoteFireObstruction(obstruction, RegimentFireStatus::OutsideArc);
            return FireLaneMask::Terrain;
        }
        const bool field_gun = shooter.platform == BattlePlatform::FieldGun;
        const bool round_shot = field_gun && length > FieldGunCanisterRangeM;
        const bool ghost = HasGhostArrows(world_, shooter);
        const auto terrain = ghost
            ? GhostArrowTerrainShot(shooter.pose.position, point, cover_, length <= FiringWeapon(shooter).range / 3.f)
            : EvaluateTerrainShot(shooter.pose.position, point, cover_, field_gun);
        if (terrain.blocked || !FortressAllowsShot(world_, shooter.pose.position, point) ||
                               MagicBlocksShot(world_, shooter.pose.position, point) ||
                               (world_.scenario.hill &&
                                !HillHasLineOfSight(*world_.scenario.hill, shooter.pose.position, point))) {
            NoteFireObstruction(obstruction, RegimentFireStatus::TerrainObstruction);
            return FireLaneMask::Terrain;
        }
        if (catapult && !require_safe) {
            aim = {target, nullptr, false, false, true, terrain.shooting_modifier};
            return terrain.shooting_modifier ? FireLaneMask::Cover : FireLaneMask::Clear;
        }
        const float lane_padding = musket ? std::max(max_radius_, LinkOccupiedNeighbors()) : max_radius_;
        // A musket's occupied-frontage blocker is definitive. Within one search the
        // shooter, formation links and positions stay fixed, but each endpoint still
        // needs both the frontage test and the original spatial candidate filter.
        const auto friendly_blocked = [&] {
            NoteFireObstruction(obstruction, RegimentFireStatus::FriendlyObstruction);
            return FireLaneMask::Friendly;
        };
        if (last_frontage && *last_frontage &&
            CrossesFormationFrontage(shooter.pose.position, line, length_squared, **last_frontage, point.z) &&
            index_.IndexedPointInSegment(from, Ground(point), lane_padding, Ground((*last_frontage)->pose.position)))
            return friendly_blocked();
        index_.QuerySegmentPayloadsInto(from, Ground(point), lane_padding, lane_);
        const bool formed_foot_bow = shooter.archer && shooter.platform == BattlePlatform::None &&
            shooter.troop != UnitTroop::Mounted && shooter.control == ControlMode::FormationControlled &&
            (shooter.ranged_weapon == RangedWeapon::Bow || shooter.ranged_weapon == RangedWeapon::None);
        const auto *regiment = formed_foot_bow || ghost ? FindRegiment(world_, shooter.regiment) : nullptr;
        const bool avalanche_bow = formed_foot_bow && regiment &&
            regiment->formation.shape == FormationShape::Avalanche &&
            !shooter.skirmisher && !shooter.skirmisher_returning;
        const bool rear_bow = formed_foot_bow && regiment && regiment->formation.shape == FormationShape::Rectangle &&
            !IsFormationFrontRank(*regiment, shooter) && IsAtFormationPost(*regiment, shooter);
        const bool ghost_rank = ghost && regiment && regiment->formation.columns &&
            shooter.slot_index / regiment->formation.columns < 3;
        const bool protected_ranks = rear_bow && world_.scenario.rules.mixed_rank_tactics &&
                                     regiment->rank_layout == RankPriority::MeleeFront;
        const float rank_depth = rear_bow
            ? float(shooter.slot_index / regiment->formation.columns) * regiment->formation.spacing_m : 0.f;
        const bool bow_can_loft = rear_bow && length >= std::max(6.f, rank_depth + 4.f);
        if (protected_ranks && !bow_can_loft && !ghost)
            return friendly_blocked();
        const bool can_arc = !siege && !UsesGunpowder(shooter.ranged_weapon) &&
                             length >= std::max(8.f, .45f * FiringWeapon(shooter).range);
        bool arced = protected_ranks;
        bool bow_loft = protected_ranks;
        const UnitState *intercept = nullptr;
        float first = 1.f;
        for (auto index : lane_) {
            const auto &friendly = world_.units[index];
            const bool ally = teams_[index] == team;
            if (friendly.id == shooter.id || (target && friendly.id == target->id) || (!ally && !siege))
                continue;
            if (ally && (musket || require_safe) && friendly.regiment != shooter.regiment &&
                CrossesFormationFrontage(shooter.pose.position, line, length_squared, friendly, point.z)) {
                if (last_frontage)
                    *last_frontage = &friendly;
                return friendly_blocked();
            }
            const Vec3 offset = Ground(friendly.pose.position) - from;
            const float t = length_squared > 0.f ? Dot(line, offset) / length_squared : 0.f;
            const Vec3 separation = offset - line * std::min(t, 1.f);
            const float radius = BodyRadius(friendly);
            const bool ordered_area = field_gun && require_safe && !target;
            if (t <= 0.f || (!ordered_area && t >= 1.f) || Dot(separation, separation) >= radius * radius)
                continue;
            if (!field_gun && ((world_.scenario.fortress && shooter.pose.position.z != point.z) ||
                std::max(shooter.pose.position.z, point.z) >= 5.f)) {
                const float shot_height = std::lerp(shooter.pose.position.z, point.z, t) + 1.4f;
                if (shot_height > friendly.pose.position.z + 1.8f ||
                    shot_height < friendly.pose.position.z)
                    continue;
            }
            if (!ally) {
                if ((round_shot || ordered_area) && (!tactical_contact || !InContact(friendly)))
                    continue;
                return FireLaneMask::Terrain;
            }
            if (contested && FriendlyContact(friendly, *target)) {
                if (t < first) {
                    intercept = &friendly;
                    first = t;
                }
            } else if (ghost_rank && friendly.regiment == shooter.regiment) {
                continue;
            } else if (shooter.regiment && friendly.regiment == shooter.regiment &&
                       (can_arc || avalanche_bow ||
                        (bow_can_loft && (friendly.archer || world_.scenario.rules.mixed_rank_tactics)))) {
                // Avalanche bows can clear their own ranks even at short range.
                arced = true;
                bow_loft |= bow_can_loft && (!friendly.archer || protected_ranks);
            } else {
                return friendly_blocked();
            }
        }
        aim = {target, intercept, contested, intercept != nullptr, arced, terrain.shooting_modifier};
        aim.bow_loft = bow_loft;
        if (intercept)
            aim.cover_modifier = EvaluateTerrainShot(shooter.pose.position, intercept->pose.position,
                                                     cover_).shooting_modifier;
        else if (contested)
            aim.friendly = NearbyFriendly(shooter, *target, team);
        if (contested)
            return FireLaneMask::Risky;
        return terrain.shooting_modifier ? FireLaneMask::Cover : FireLaneMask::Clear;
    }

    bool SelectableTarget(const UnitState &shooter, const UnitState &target, int32_t team,
                          bool explicit_screen = false) const {
        if (!target.alive || teams_[UnitIndex(target)] == team || !ArtilleryCanTarget(world_, shooter, target) ||
            IsTimeSuspended(world_, target.regiment, target.id))
            return false;
        if (target.skirmisher && !explicit_screen && !shooter.skirmisher && !IsSiegeEngine(shooter.platform) &&
            !world_.scenario.rules.formed_fire_on_skirmishers) {
            const auto *regiment = FindRegiment(world_, shooter.regiment);
            if (!regiment || !regiment->loose_skirmish)
                return false;
        }
        return target.regiment || !world_.scenario.rules.local_melee ||
               contact_.RangedTargetAllowed(target, shooter.skirmisher);
    }

    RangedAim AimAt(const UnitState &shooter, const UnitState &target, int32_t team,
                    FireDiscipline discipline = FireDiscipline::AtWill,
                    const UnitState **last_frontage = nullptr, bool require_safe = false,
                    bool explicit_screen = false, RegimentFireStatus *obstruction = nullptr) {
        if (!SelectableTarget(shooter, target, team, explicit_screen))
            return {};
        const float distance = ProjectileDistance(shooter.pose.position, target.pose.position);
        const float range = RangeAt(shooter, target, discipline);
        if (distance > range) {
            NoteFireObstruction(obstruction, RegimentFireStatus::OutOfRange);
            return {};
        }
        RangedAim aim;
        AssessLane(shooter, target.pose.position, &target, team, aim, last_frontage, require_safe, obstruction);
        if (aim.target) {
            aim.hit_chance = RangedHitChance(world_, shooter, target, aim, distance, range, true, presence_);
            if (aim.hit_chance <= 0.f) {
                NoteFireObstruction(obstruction, RegimentFireStatus::ImpossibleShot);
                return {.impossible = true};
            }
        }
        return aim;
    }

  public:
    TacticalArchery(const World &world, const LocalMelee &contact, std::span<const Obstacle> cover,
                    FinalGroundIndex *positions = nullptr)
        : world_(world), contact_(contact), cover_(cover), presence_(GetOfficerPresence(world)),
          owned_geometry_(positions ? std::nullopt : std::optional<FinalGroundIndex>(std::in_place, world, contact)),
          index_((positions ? *positions : *owned_geometry_).Index()),
          teams_((positions ? *positions : *owned_geometry_).Teams()),
          max_radius_((positions ? *positions : *owned_geometry_).MaxRadius()),
          owned_units_(world.units.size()), units_(owned_units_) {
    }

    // The parent remains alive until the workers finish. Buffers belong to the worker or its query session.
    TacticalArchery(const TacticalArchery &shared, std::span<ShotUnit> units)
        : world_(shared.world_), contact_(shared.contact_), cover_(shared.cover_), presence_(shared.presence_),
          index_(shared.index_), teams_(shared.teams_), max_radius_(shared.max_radius_),
          units_(units) {}

    template <class Search>
    void SearchWithWorkerScratch(Search &&search) const {
        thread_local std::vector<ShotUnit> cache;
        cache.resize(world_.units.size());
        std::ranges::fill(cache, ShotUnit{});
        TacticalArchery queries(*this, cache);
        search(queries);
    }

    FireLaneMask Preview(const UnitState &shooter, Vec3 point, float sample_radius, int32_t team,
                         FireDiscipline discipline) {
        if (InContact(shooter) && (!IsSiegeEngine(shooter.platform) || world_.scenario.rules.local_melee ||
                                   world_.scenario.rules.regiment_tactics))
            return FireLaneMask::Melee;
        index_.QueryRadiusPayloadsInto(Ground(point), sample_radius, candidates_);
        const UnitState *nearest = nullptr;
        float best = sample_radius;
        for (auto index : candidates_) {
            const auto &unit = world_.units[index];
            if (!SelectableTarget(shooter, unit, team) ||
                ProjectileDistance(shooter.pose.position, unit.pose.position) > RangeAt(shooter, unit, discipline))
                continue;
            const float distance = Distance(Ground(unit.pose.position), Ground(point));
            if (distance <= best) {
                best = distance;
                nearest = &unit;
            }
        }
        RangedAim aim;
        const Vec3 endpoint = nearest ? nearest->pose.position : point;
        const auto mask = AssessLane(shooter, endpoint, nearest, team, aim);
        if (aim.target && RangedHitChance(world_, shooter, *nearest, aim,
            ProjectileDistance(shooter.pose.position, endpoint), RangeAt(shooter, *nearest, discipline),
            true, presence_) <= 0.f)
            return FireLaneMask::ImpossibleShot;
        return mask == FireLaneMask::Clear && SmokeObscures(world_, shooter.pose.position, endpoint)
            ? FireLaneMask::Cover : mask;
    }

    struct Impact {
        const UnitState *unit{};
        float damage{};
        RegimentId supply{};
    };

    std::array<Impact, 9> CanisterSpread(const UnitState &shooter, Vec3 aim, UnitId primary,
                                        int32_t team, float launch_range) {
        constexpr float radius = 5.5f;
        constexpr float cosine = .955f;
        constexpr float sine = .2966f;
        const auto origin = Ground(shooter.pose.position);
        const auto center = Ground(aim);
        const auto axis = center - origin;
        const float axis_length = Length(axis);
        std::array<Impact, 9> spread{};
        if (axis_length <= .001f)
            return spread;

        const auto direction = axis * (1.f / axis_length);
        index_.QueryRadiusPayloadsInto(center, radius, candidates_);
        std::ranges::sort(candidates_, {}, [&](size_t index) {
            const auto offset = Ground(world_.units[index].pose.position) - center;
            return std::pair{Dot(offset, offset), index};
        });
        size_t count = 0;
        for (const auto index : candidates_) {
            const auto &unit = world_.units[index];
            const auto ray = Ground(unit.pose.position) - origin;
            const float length = Length(ray);
            if (unit.id == primary || length > std::min(FieldGunCanisterRangeM, launch_range) ||
                length > RangeAt(shooter, unit, FireDiscipline::AtWill) || !SelectableTarget(shooter, unit, team) ||
                Dot(axis, ray) < axis_length * length * cosine)
                continue;
            RangedAim pellet;
            AssessLane(shooter, unit.pose.position, &unit, team, pellet);
            if (!pellet.target)
                continue;
            const float axial = Dot(direction, ray);
            const float lateral = Length(ray - direction * axial);
            const float fraction = std::clamp(lateral / std::max(.01f, std::min(radius, length * sine)), 0.f, 1.f);
            const float damage = shooter.weapon.damage * std::lerp(.92f, .42f, fraction);
            spread[count++] = {&unit, std::max(0.f, damage - unit.armour)};
            if (count == spread.size())
                break;
        }
        return spread;
    }

    std::array<Impact, 4> RoundShot(const UnitState &shooter, const PendingAttack &attack,
                                    float damage) {
        const auto &trajectory = *attack.round_shot;
        const auto from = Ground(trajectory.origin);
        const auto axis = Ground(trajectory.aim) - from;
        const float distance = Length(axis);
        std::array<Impact, 4> hits{};
        if (distance < .001f)
            return hits;

        constexpr float penetration_distance = 14.f;
        const auto direction = axis * (1.f / distance);
        const float length = std::min(attack.range_m, distance + penetration_distance);
        const auto middle = from + direction * (length * .5f);
        index_.QueryRadiusPayloadsInto(middle, length * .5f + max_radius_, candidates_);
        std::vector<std::pair<float, size_t>> collisions;
        const auto add_intersection = [&](size_t index, Vec3 position, float radius) {
            const auto offset = Ground(position) - from;
            const float axial = Dot(offset, direction);
            const auto lateral = offset - direction * axial;
            const float intersection = radius * radius - Dot(lateral, lateral);
            if (axial <= 0.f || intersection < 0.f)
                return;
            const float entry = std::max(0.f, axial - std::sqrt(intersection));
            if (entry <= length)
                collisions.emplace_back(entry, index);
        };
        for (const auto index : candidates_) {
            const auto &unit = world_.units[index];
            if (unit.id != shooter.id && ArtilleryCanTarget(world_, shooter, unit))
                add_intersection(index, unit.pose.position, BodyRadius(unit));
        }
        for (size_t i = 0; i < world_.regiments.size(); ++i) {
            const auto &cart = world_.regiments[i].artillery_supply;
            if (cart && cart->status == ArtillerySupplyStatus::EnRoute)
                add_intersection(world_.units.size() + i, cart->pose.position, ArtillerySupplyRadius);
        }
        std::ranges::sort(collisions);

        const auto team = UnitTeam(world_, shooter);
        size_t count = 0;
        size_t limit = hits.size();
        for (const auto &[entry, index] : collisions) {
            const auto point = from + direction * entry;
            if (EvaluateTerrainShot(from, point, cover_, true).blocked ||
                (world_.scenario.hill && !HillHasLineOfSight(*world_.scenario.hill, from, point)))
                break;
            if (index >= world_.units.size()) {
                const auto &battery = world_.regiments[index - world_.units.size()];
                if (battery.team != team && count < limit)
                    hits[count] = {nullptr, damage, battery.id};
                break;
            }
            const auto &unit = world_.units[index];
            if (teams_[index] == team || InContact(unit))
                break;

            if (unit.troop == UnitTroop::Mounted)
                limit = std::min(limit, size_t(3));
            if (count == limit)
                break;
            const float amount = std::max(0.f, damage - unit.armour);
            hits[count++] = {&unit, amount};
            if (count == limit || amount < unit.health || unit.skirmisher || unit.skirmisher_returning)
                break;
            damage *= .96f;
        }
        return hits;
    }

    RangedAim PickManualGun(const UnitState &gun, const UnitState &target, int32_t team,
                            RegimentFireStatus *obstruction = nullptr) {
        if (InContact(gun))
            return {};
        return AimAt(gun, target, team, FireDiscipline::AtWill, nullptr, false, false, obstruction);
    }

    std::optional<float> AreaShotDistance(const UnitState &gun, Vec3 point, int32_t team,
                                         FireDiscipline discipline, RegimentFireStatus *obstruction = nullptr) {
        const auto distance = ProjectileDistance(gun.pose.position, point);
        if (gun.platform != BattlePlatform::FieldGun || InContact(gun))
            return std::nullopt;
        if (distance <= .001f || distance > ProjectileRange(world_, gun, point, discipline)) {
            NoteFireObstruction(obstruction, RegimentFireStatus::OutOfRange);
            return std::nullopt;
        }
        RangedAim aim;
        const auto lane = AssessLane(gun, point, nullptr, team, aim, nullptr, true, obstruction);
        if (lane != FireLaneMask::Clear && lane != FireLaneMask::Cover)
            return std::nullopt;
        return distance;
    }

    RangedAim PickForFile(const UnitState &shooter, const RegimentState *regiment, int32_t team,
                         uint64_t *checks, StepProfile *profile) {
        // A formed musket front shares one target search per section. Bows, horsemen,
        // detached shooters and rear ranks choose targets from their own positions.
        // A soldier taking a front post from an officer keeps his permanent rear slot.
        // He aims independently because that slot has no entry in the front cache.
        if (!regiment || regiment->formation.shape != FormationShape::Rectangle || regiment->loose_skirmish ||
            !IsMusket(shooter) || shooter.platform != BattlePlatform::None || shooter.troop == UnitTroop::Mounted ||
            shooter.slot_index >= regiment->formation.columns || !IsFormationFrontRank(*regiment, shooter) ||
            !IsAtFormationPost(*regiment, shooter))
            return Pick(shooter, regiment, team, checks);
        if (InContact(shooter))
            return {};

        if (fronts_.empty())
            fronts_.resize(world_.regiments.size());
        auto &front = fronts_[size_t(regiment - world_.regiments.data())];
        if (front.empty()) {
            front.resize(std::min<size_t>(regiment->formation.columns, regiment->slots.size()));
            for (const auto id : regiment->units) {
                const auto *member = FindUnit(world_, id);
                if (member && member->slot_index < front.size() && IsFormationFrontRank(*regiment, *member) &&
                    IsAtFormationPost(*regiment, *member) &&
                    member->platform == BattlePlatform::None && (member->archer || member->ranged_attack))
                    front[member->slot_index].shooter = member;
            }
        }
        constexpr size_t section_width = 5;
        const size_t first = shooter.slot_index / section_width * section_width;
        const size_t end = std::min(first + section_width, front.size());
        // An empty middle file is covered by the nearest compatible figure. Reload
        // and ammunition affect the ability to shoot, not the ability to observe.
        auto representative = size_t(shooter.slot_index);
        size_t closest = 2 * section_width;
        for (size_t file = first; file < end; ++file) {
            const auto *member = front[file].shooter;
            if (!member || member->ranged_weapon != shooter.ranged_weapon ||
                FiringWeapon(*member).range != FiringWeapon(shooter).range)
                continue;
            const auto distance = size_t(std::abs(int(2 * (file - first)) - int(end - first - 1)));
            if (distance < closest) {
                closest = distance;
                representative = file;
            }
        }
        if (profile)
            ++profile->front_rank_aim_requests;
        auto &file = front[representative];
        if (!file.aim) {
            if (profile)
                ++profile->front_rank_aim_searches;
            file.aim = Pick(*file.shooter, regiment, team, checks);
        }
        if (file.shooter == &shooter)
            return *file.aim;
        const bool directed = UsesDirectedFire(shooter, regiment);
        const auto *selected = file.aim->target;
        const auto discipline = directed ? regiment->fire_discipline : FireDiscipline::AtWill;
        bool impossible = file.aim->impossible;
        if (selected) {
            const bool ordered_figure = regiment->order && regiment->order->status == OrderStatus::Active &&
                IsAttacking(regiment->order->type) && regiment->order->target_unit;
            if (!directed && !ordered_figure && !selected->d20 && IsHistoricalInfantryMusket(world_, shooter)) {
                // Follow the observer's bearing into the same occupied enemy rank.
                // A file may check one neighboring aim before using the shared one.
                const auto offset = shooter.pose.position - file.shooter->pose.position;
                if (const auto *candidate = OffsetRankTarget(*selected, offset)) {
                    const auto aim = AimAt(shooter, *candidate, team);
                    if (aim.target)
                        return aim;
                }
            }
            const bool screen = ActiveFireDesignation(regiment).mode == RegimentFireMode::TargetScreen;
            const auto aim = AimAt(shooter, *selected, team, discipline, nullptr, directed, screen);
            if (aim.target)
                return aim;
            impossible = aim.impossible;
        }
        // Keep the formation's shared bearing unless this file has no mathematical chance there.
        return directed || impossible ? Pick(shooter, regiment, team, checks) : RangedAim{};
    }

    RangedAim Pick(const UnitState &shooter, const RegimentState *regiment, int32_t team,
                   uint64_t *checks, RegimentFireStatus *obstruction = nullptr, bool bombard_posts = false) {
        const bool tower_archer = IsSiegeTowerArcher(world_, shooter.id);
        if (!tower_archer && InContact(shooter) && (!IsSiegeEngine(shooter.platform) || world_.scenario.rules.local_melee ||
                                   world_.scenario.rules.regiment_tactics)) {
            NoteFireObstruction(obstruction, RegimentFireStatus::MeleeObstruction);
            return {};
        }
        const bool directed = UsesDirectedFire(shooter, regiment);
        const auto designation = directed ? ActiveFireDesignation(regiment) : RegimentFireDirective{};
        const auto discipline = directed ? regiment->fire_discipline : FireDiscipline::AtWill;
        const float max_range = EnchantedProjectileRange(world_, shooter, discipline) + FireHeight(shooter);
        if (shooter.control == ControlMode::PlayerControlled) {
            const auto *target = FindUnit(world_, shooter.attack_target);
            if (!target)
                return {};
            auto result = AimAt(shooter, *target, team, discipline);
            const bool lizard = IsSiegeLizard(world_, shooter);
            if (result.target || (!shooter.dragon_body_wound_limit && !lizard))
                return result;

            // The input can name a target before movement or firing-lane checks.
            // Keep its bearing preference among the actual clear shots.
            const auto origin = Ground(shooter.pose.position);
            const auto forward = Forward(FiringSectorYaw(world_, shooter, regiment));
            index_.QueryEnemyRadiusPayloadsUnorderedInto(origin, max_range, candidates_, team);
            if (checks)
                *checks += candidates_.size();
            std::pair<float, UnitId> best_rank;
            for (const auto i : candidates_) {
                const auto &candidate = world_.units[i];
                if (candidate.id == target->id)
                    continue;
                const auto offset = Ground(candidate.pose.position) - origin;
                const float distance = Length(offset);
                const float range = RangeAt(shooter, candidate, discipline);
                if (range <= 0.f || distance > range || !InProjectileArc(offset, forward, distance, lizard))
                    continue;
                const auto rank = ControlledProjectileTargetRank(candidate, offset, forward, distance, range);
                if (result.target && rank >= best_rank)
                    continue;
                const auto alternate = AimAt(shooter, candidate, team, discipline);
                if (alternate.target) {
                    result = alternate;
                    best_rank = rank;
                }
            }
            return result;
        }

        UnitId ordered_unit{};
        RegimentId ordered_regiment{};
        if (regiment) {
            ordered_regiment = regiment->ai_target;
            if (regiment->order && IsAttacking(regiment->order->type) &&
                regiment->order->status == OrderStatus::Active) {
                ordered_unit = regiment->order->target_unit;
                ordered_regiment = regiment->order->target_regiment;
            }
        }

        // Prefer a safe shot and respect target orders before comparing firing opportunities.
        RangedAim result;
        bool impossible = false;
        TargetRank best;
        const UnitState *last_frontage = nullptr;
        const auto frontage_cache = IsMusket(shooter) ? &last_frontage : nullptr;
        const bool field_gun = shooter.platform == BattlePlatform::FieldGun;
        const bool fortress_ballista = IsFortressBallista(world_, shooter, regiment);
        const auto *fort = world_.scenario.fortress ? &*world_.scenario.fortress : nullptr;
        const bool suppress_wall_archers = fort && fort->castle_town && IsSiegeAttacker(world_, team) &&
            shooter.pose.position.z <= fort->center.z &&
            (shooter.ranged_weapon == RangedWeapon::Bow || shooter.ranged_weapon == RangedWeapon::Crossbow);
        // Share the surviving battery's ammunition between wall posts and counterbattery work.
        const bool prefer_battery = shooter.ammunition_remaining % 2 != 0;
        const float cosine_half_arc = IsSiegeEngine(shooter.platform) ? SiegeArcCosine : InfantryArcCosine;
        const auto forward = Forward(FiringSectorYaw(world_, shooter, regiment));
        // The roof gallery has firing positions along all four sides. The chassis
        // keeps its heading while an archer on the gallery turns to a clear target.
        const bool can_pivot = tower_archer || DaykanWallPostCanPivot(world_, shooter, regiment);
        const bool tactical_contact = world_.scenario.rules.local_melee || world_.scenario.rules.regiment_tactics;
        const bool prefer_clear_aim = world_.scenario.rules.regiment_tactics && !directed &&
            !IsSiegeEngine(shooter.platform) && !world_.smoke.empty();
        if (field_gun)
            artillery_targets_.clear();
        // World units are ID-sorted, so dense payload order preserves target and blocker ties.
        const auto origin = Ground(shooter.pose.position);
        constexpr float angle_tolerance = .00001f;
        if (!can_pivot && !obstruction && Dot(forward, forward) <= 1.01f) {
            // With right perpendicular to forward, |Dot(right, delta)| <= |forward| * |delta|.
            // The slightly widened planes therefore reject only figures the exact arc would reject.
            const Vec3 right{-forward.y, forward.x, 0.f};
            const float slope = cosine_half_arc * .99f;
            const std::array normals{forward + right * slope, forward - right * slope};
            const float plane_tolerance = angle_tolerance +
                16.f * std::numeric_limits<float>::epsilon() * (max_range + angle_tolerance);
            index_.QueryEnemyRadiusPayloadsUnorderedInto(origin, max_range, candidates_, team, normals, plane_tolerance);
        } else {
            index_.QueryEnemyRadiusPayloadsUnorderedInto(origin, max_range, candidates_, team);
        }
        bool target_in_range = false;
        // Only figures returned by the targeting query count here. Lane queries still see both teams.
        if (checks)
            *checks += candidates_.size();
        for (auto index : candidates_) {
            const auto &target = world_.units[index];
            if (designation.target && (target.regiment != designation.target ||
                (designation.mode == RegimentFireMode::TargetScreen && !target.skirmisher) ||
                (designation.mode == RegimentFireMode::TargetRegiment && target.skirmisher)))
                continue;
            const bool enemy_battery = IsSiegeEngine(target.platform);
            if (bombard_posts && !enemy_battery) {
                const auto *post = FindRegiment(world_, target.regiment);
                if (!post || !post->wall_detachment)
                    continue;
            }
            const auto delta = target.pose.position - shooter.pose.position;
            const auto ground = Ground(delta);
            const float angle = Dot(forward, ground) + angle_tolerance;
            if (!can_pivot && !obstruction && angle < 0.f)
                continue;
            const float ground_distance = Length(ground);
            const float width = ground_distance * cosine_half_arc;
            const bool outside_arc = field_gun ? !(angle >= width) : angle < width;
            if (!can_pivot && outside_arc && !obstruction)
                continue;
            const float distance = ground_distance;
            const float target_range = RangeAt(shooter, target, discipline);
            if (distance > target_range)
                continue;
            target_in_range = true;
            if (outside_arc && !can_pivot) {
                NoteFireObstruction(obstruction, RegimentFireStatus::OutsideArc);
                continue;
            }
            // Ballistae also screen the approach. At longer range, try enemy
            // artillery first and fall back to troops with clear firing lanes.
            constexpr float BallistaCloseSupportRange = 20.f * ProjectileRangeScale;
            const bool preferred_target = bombard_posts ? enemy_battery == prefer_battery :
                fortress_ballista && (distance <= BallistaCloseSupportRange || target.platform == BattlePlatform::Catapult);
            const bool wall_archer = suppress_wall_archers && target.archer && target.platform == BattlePlatform::None &&
                target.pose.position.z >= fort->center.z + .5f * fort->walk_height;
            const int priority = target.id == ordered_unit ? 0 :
                                 ordered_regiment && target.regiment == ordered_regiment ? 1 :
                                 preferred_target || wall_archer ? 2 : 3;
            auto rank = TargetRank{InContact(target), priority, distance, index};
            if (field_gun) {
                if (!tactical_contact || !std::get<0>(rank))
                    artillery_targets_.push_back(rank);
                continue;
            }
            if (result.target && rank >= best)
                continue;
            // To compare shots at a glance, treat smoke as the extra distance
            // that would produce the same loss of accuracy. Test only shots
            // that could displace the current choice even without smoke.
            if (prefer_clear_aim && priority != 0 && SmokeObscures(world_, shooter.pose.position, target.pose.position)) {
                std::get<2>(rank) = std::lerp(target_range, distance, SmokeAccuracy);
                if (result.target && rank >= best)
                    continue;
            }
            const auto aim = AimAt(shooter, target, team, discipline, frontage_cache, directed,
                                   designation.mode == RegimentFireMode::TargetScreen, obstruction);
            impossible |= aim.impossible;
            if (aim.target) {
                result = aim;
                best = rank;
            }
        }
        if (field_gun) {
            // Test terrain and the firing lane in preference order, stopping at the first valid shot.
            std::ranges::sort(artillery_targets_);
            for (const auto &rank : artillery_targets_) {
                const auto aim = AimAt(shooter, world_.units[std::get<3>(rank)], team, discipline, nullptr, directed,
                                       designation.mode == RegimentFireMode::TargetScreen, obstruction);
                impossible |= aim.impossible;
                if (aim.target)
                    return aim;
            }
        }
        if (!target_in_range)
            NoteFireObstruction(obstruction, RegimentFireStatus::OutOfRange);
        if (!result.target)
            result.impossible = impossible;
        return result;
    }
};
} // namespace

UnitId SelectControlledFigureTarget(const World &world, const UnitState &unit, float aim_yaw) {
    if (!std::isfinite(aim_yaw) || !unit.alive)
        return {};
    const bool lizard = IsSiegeLizard(world, unit);
    if (!lizard)
        if (const auto *target = ClosestControlledMeleeTarget(world, unit, aim_yaw, nullptr))
            return target->id;
    if ((!lizard && (!unit.ranged_attack || unit.pose.position.z > FlightHeight(FlightAltitude::Low))) ||
        !HasProjectileAmmunition(world, unit))
        return {};

    const auto cover = ProjectileCover(world);
    UnitId target;
    std::pair<float, UnitId> best_rank;
    const auto team = UnitTeam(world, unit);
    const auto from = unit.pose.position;
    const auto forward = Forward(aim_yaw);
    for (const auto &candidate : world.units) {
        if (!candidate.alive || UnitTeam(world, candidate) == team || !ArtilleryCanTarget(world, unit, candidate) ||
            IsTimeSuspended(world, candidate.regiment, candidate.id))
            continue;
        const auto to = candidate.pose.position;
        const auto offset = Ground(to - from);
        const float distance = Length(offset);
        const float range = ProjectileRange(world, unit, to);
        if (range <= 0.f || distance > range || !InProjectileArc(offset, forward, distance, lizard) ||
            (lizard && distance < CatapultMinimumRange(world, unit)))
            continue;
        const auto rank = ControlledProjectileTargetRank(candidate, offset, forward, distance, range);
        if (target && rank >= best_rank)
            continue;
        if (EvaluateTerrainShot(from, to, cover).blocked || !FortressAllowsShot(world, from, to) ||
            MagicBlocksShot(world, from, to) ||
            (world.scenario.hill && !HillHasLineOfSight(*world.scenario.hill, from, to)))
            continue;
        target = candidate.id;
        best_rank = rank;
    }
    return target;
}
float BaseProjectileRange(const UnitSpec &unit) {
    return BaseProjectileRange(FiringWeapon(unit));
}

float ProjectileDistance(Vec3 from, Vec3 to) {
    return Length(Ground(to - from));
}

float ProjectileRange(const World &world, const UnitState &unit, Vec3 target, FireDiscipline discipline) {
    const float base = EnchantedProjectileRange(world, unit, discipline);
    if (!world.scenario.fortress || unit.pose.position.z <= target.z)
        return base;
    const float height = FortificationFireHeight(world, unit.pose.position);
    return height > 0.f ? base + std::max(0.f, height - FortificationFireHeight(world, target)) : base;
}

float MaxProjectileRange(const World &world, const UnitState &unit, FireDiscipline discipline) {
    return EnchantedProjectileRange(world, unit, discipline) + FortificationFireHeight(world, unit.pose.position);
}

bool HasProjectileAmmunition(const World &world, const UnitState &unit) {
    return unit.ammunition_remaining || (!unit.ammunition && !unit.ranged_attack) ||
           UsesFortressArrowSupply(world, unit);
}

bool HasPresenceShooter(const World &world, const RegimentState &regiment) {
    if (regiment.panic)
        return false;
    return std::ranges::any_of(regiment.units, [&](UnitId id) {
        const auto *shooter = FindUnit(world, id);
        return shooter && shooter->alive && ReceivesPresenceAccuracy(*shooter, regiment) &&
            (shooter->archer || shooter->ranged_attack) && shooter->archer_skill > 0.f &&
            FiringWeapon(*shooter).range > 0.f && HasProjectileAmmunition(world, *shooter) &&
            ParticipatesInCombat(world, *shooter, shooter->archer && IsSiegeTowerArcher(world, id));
    });
}

namespace {
bool IsVolleyShooter(const UnitState &unit) {
    return unit.control == ControlMode::FormationControlled && unit.platform == BattlePlatform::None &&
        !unit.skirmisher && !unit.skirmisher_returning && unit.ranged_weapon != RangedWeapon::Arcane &&
        (unit.archer || unit.ranged_attack) && unit.archer_skill > 0.f && FiringWeapon(unit).range > 0.f;
}

bool VolleyRelease(const World &w, const RegimentState *r, const UnitState &unit) {
    return r && IsVolleyShooter(unit) && HasOfficerOrder(w, *r, OfficerOrderAction::Volley) &&
        w.tick - r->officer_order.started_tick == OfficerVolleyPreparationTicks;
}
Tick VolleyWeaponReady(const UnitState &unit) {
    return unit.ranged_attack ? unit.ranged_ready_tick : unit.ready_tick;
}

bool CanPrepareVolley(const World &w, const RegimentState &r, const UnitState &unit, Tick release_tick) {
    const bool kneeling = CanKneelToFire(w, unit, &r);
    const Tick ready_by = kneeling ? w.tick : release_tick;
    return IsVolleyShooter(unit) && ParticipatesInCombat(w, unit, false) &&
        unit.personal_combat.stagger_until <= (kneeling ? w.tick : release_tick) &&
        !unit.dagger_drawn && HasProjectileAmmunition(w, unit) && CanFireFromRank(w, unit, &r) &&
        (!unit.kneeling_fire_tick || unit.kneeling_fire_tick == release_tick) &&
        VolleyWeaponReady(unit) <= ready_by;
}
} // namespace

OfficerOrderStatus AssessOfficerVolley(const World &w, const RegimentState &r, Tick release_tick) {
    using Status = OfficerOrderStatus;
    if (r.fire_discipline == FireDiscipline::Cease)
        return Status::FireCeased;
    if (r.order && r.order->status == OrderStatus::Active && r.order->type == OrderType::MeleeAssault)
        return Status::Busy;
    if (ActiveFireDesignation(&r).mode == RegimentFireMode::TargetArea)
        return Status::NoTarget;
    std::vector<Obstacle> cover;
    std::optional<LocalMelee> contact;
    std::optional<TacticalArchery> archery;
    bool has_shooter = false;
    for (const auto id : r.units) {
        const auto *u = FindUnit(w, id);
        if (!u || !CanPrepareVolley(w, r, *u, release_tick))
            continue;
        if (!archery) {
            cover = ProjectileCover(w);
            contact.emplace(w, 0.f);
            archery.emplace(w, *contact, cover);
        }
        if (w.scenario.rules.local_melee &&
            (!contact->CanAcquire(*u) || contact->DaggerDrawn(*u) ||
             (u->ranged_attack && !contact->RangedTargetAllowed(*u, false))))
            continue;
        has_shooter = true;
        if (archery->Pick(*u, &r, r.team, nullptr).target)
            return Status::Ready;
    }
    return has_shooter ? Status::NoTarget : Status::NoShooters;
}

void PrepareOfficerVolley(World &w, RegimentState &r) {
    static_assert(OfficerVolleyPreparationTicks >= KneelingFireWindupTicks);
    const Tick release = r.officer_order.started_tick + OfficerVolleyPreparationTicks;
    for (const auto id : r.units) {
        auto *unit = FindUnit(w, id);
        if (!unit->kneeling_fire_tick && CanKneelToFire(w, *unit, &r) && CanPrepareVolley(w, r, *unit, release))
            unit->kneeling_fire_tick = release;
    }
}

void CancelOfficerVolleyWindup(World &w, RegimentState &r) {
    const Tick release = r.officer_order.started_tick + OfficerVolleyPreparationTicks;
    for (const auto id : r.units) {
        auto *unit = FindUnit(w, id);
        // An ordinary shot scheduled before this order is due earlier. A
        // completed volley shot keeps the recovery of the regular firing pose.
        if (unit->kneeling_fire_tick == release && VolleyWeaponReady(*unit) <= release)
            unit->kneeling_fire_tick = 0;
    }
}

RegimentFireStatus AssessRegimentSiegeTarget(const World &world, RegimentId id, uint32_t segment) {
    using Status = RegimentFireStatus;
    const auto *regiment = FindRegiment(world, id);
    if (!regiment || !IsSiegeAttacker(world, regiment->team) || !SiegeSegmentIntact(world, segment))
        return Status::NoTarget;
    const bool waiting = regiment->panic || IsDeploying(world, *regiment) || regiment->following_officer ||
        regiment->waypoint < regiment->route.size();
    auto status = Status::NoAmmunition;
    for (const auto id : regiment->units) {
        const auto *unit = FindUnit(world, id);
        if (!unit || !unit->alive || unit->platform != BattlePlatform::Catapult ||
            !HasProjectileAmmunition(world, *unit))
            continue;
        if (!CanReachSiegeSegment(world, *unit, segment, regiment->fire_discipline)) {
            if (status != Status::Waiting)
                status = Status::OutOfRange;
            continue;
        }
        if (!waiting && unit->ready_tick <= world.tick)
            return Status::Ready;
        status = Status::Waiting;
    }
    return status;
}

RegimentFireStatus AssessRegimentFireDirective(const World &world, RegimentId id) {
    const auto *regiment = FindRegiment(world, id);
    if (!regiment)
        return RegimentFireStatus::NoDesignation;
    if (regiment->fire_discipline == FireDiscipline::Cease)
        return RegimentFireStatus::Ceased;
    const auto designation = ActiveFireDesignation(regiment);
    if (!IsFireDesignation(designation.mode))
        return RegimentFireStatus::NoDesignation;
    if (designation.target) {
        const auto *enemy = FindRegiment(world, designation.target);
        const bool screen = designation.mode == RegimentFireMode::TargetScreen;
        if (!enemy || std::ranges::none_of(enemy->units, [&](UnitId target) {
                const auto *unit = FindUnit(world, target);
                return unit && unit->alive && unit->skirmisher == screen;
            }))
            return RegimentFireStatus::NoTarget;
    }

    std::vector<Obstacle> cover;
    std::optional<LocalMelee> contact;
    std::optional<TacticalArchery> archery;
    bool has_ammunition = false;
    bool has_ready_shooter = false;
    auto obstruction = RegimentFireStatus::Blocked;
    for (const auto shooter : regiment->units) {
        const auto *unit = FindUnit(world, shooter);
        if (!unit || !unit->alive || unit->control == ControlMode::PlayerControlled ||
            (!unit->archer && !unit->ranged_attack) ||
            (designation.mode == RegimentFireMode::TargetArea && unit->platform != BattlePlatform::FieldGun))
            continue;
        if (!HasProjectileAmmunition(world, *unit))
            continue;
        has_ammunition = true;
        const auto ready = unit->ranged_attack ? unit->ranged_ready_tick : unit->ready_tick;
        if (regiment->panic || IsDeploying(world, *regiment) || ready > world.tick ||
            !CanFireFromRank(world, *unit, regiment) ||
            (unit->platform == BattlePlatform::FieldGun && !FieldGunCanFireWhenStationary(world, *unit)) ||
            (regiment->order && regiment->order->status == OrderStatus::Active &&
             regiment->order->type == OrderType::MeleeAssault && !unit->skirmisher &&
             !IsSiegeEngine(unit->platform)))
            continue;
        has_ready_shooter = true;
        if (!archery) {
            cover = ProjectileCover(world);
            contact.emplace(world, 0.f);
            archery.emplace(world, *contact, cover);
        }
        const bool clear = designation.mode == RegimentFireMode::TargetArea
            ? bool(archery->AreaShotDistance(*unit, designation.point, regiment->team, regiment->fire_discipline,
                                             &obstruction))
            : bool(archery->Pick(*unit, regiment, regiment->team, nullptr, &obstruction).target);
        if (clear)
            return RegimentFireStatus::Ready;
    }
    if (!has_ammunition)
        return RegimentFireStatus::NoAmmunition;
    return has_ready_shooter ? obstruction : RegimentFireStatus::Waiting;
}


ManualFieldGunAim AssessManualFieldGun(const World &world, UnitId officer_id, UnitId target_id, UnitId station) {
    using Status = ManualFieldGunStatus;
    ManualFieldGunAim result;
    const auto *officer = FindUnit(world, officer_id);
    const auto *battery = officer ? FindRegiment(world, officer->regiment) : nullptr;
    if (!battery || world.controlled != officer_id || officer->platform != BattlePlatform::None ||
        !CanCommandRegiment(world, officer_id, battery->id))
        return result;

    const auto *target = FindUnit(world, target_id);
    if (target && (!target->alive || UnitTeam(world, *target) == battery->team))
        target = nullptr;
    const UnitState *nearest = nullptr, *within_reach = nullptr, *ready = nullptr;
    const UnitState *reloading = nullptr, *deploying = nullptr, *firing = nullptr;
    std::optional<LocalMelee> contact;
    const auto distance = [&](const UnitState &gun) {
        return Distance(officer->pose.position, gun.pose.position);
    };
    const auto closer = [&](const UnitState &gun, const UnitState *current) {
        return !current || std::pair{distance(gun), gun.id} < std::pair{distance(*current), current->id};
    };
    for (const auto id : battery->units) {
        if (station && station != id)
            continue;
        const auto *gun = FindUnit(world, id);
        if (!gun || !gun->alive || gun->platform != BattlePlatform::FieldGun)
            continue;
        if (closer(*gun, nearest))
            nearest = gun;
        if (distance(*gun) > FieldGunOfficerReachM)
            continue;
        if (closer(*gun, within_reach))
            within_reach = gun;
        if (!gun->ammunition_remaining)
            continue;
        if (!FieldGunCanFireWhenStationary(world, *gun)) {
            if (closer(*gun, deploying))
                deploying = gun;
            continue;
        }
        if (gun->ready_tick > world.tick) {
            if (!reloading || gun->ready_tick < reloading->ready_tick ||
                (gun->ready_tick == reloading->ready_tick && closer(*gun, reloading)))
                reloading = gun;
            continue;
        }
        if (!CanFireFromRank(world, *gun, battery))
            continue;
        if (closer(*gun, ready))
            ready = gun;
        if (!target || FieldGunTargetGeometry(world, *gun, *target) != Status::Ready || !closer(*gun, firing))
            continue;
        if (world.scenario.rules.local_melee) {
            if (!contact)
                contact.emplace(world, 0.f);
            if (!contact->CanAcquire(*gun) || contact->DaggerDrawn(*gun))
                continue;
        }
        firing = gun;
    }
    const auto *gun = firing ? firing : ready ? ready : reloading ? reloading
                             : deploying ? deploying : within_reach ? within_reach : nearest;
    if (!gun)
        return result;
    result.gun = gun->id;
    result.range_m = target ? ProjectileRange(world, *gun, target->pose.position) : MaxProjectileRange(world, *gun);
    result.ammunition = gun->ammunition_remaining;
    result.ready_tick = gun->ready_tick;
    if (!within_reach)
        result.status = Status::Distant;
    else if (battery->panic || IsDeploying(world, *battery))
        result.status = Status::Unavailable;
    else if (!ready)
        result.status = reloading ? Status::Reloading : deploying ? Status::Deploying
                                  : gun->ammunition_remaining ? Status::Unavailable : Status::Empty;
    else if (!target)
        result.status = Status::NoTarget;
    else {
        result.target = target->id;
        result.point = target->pose.position;
        result.distance_m = ProjectileDistance(gun->pose.position, result.point);
        result.status = FieldGunTargetGeometry(world, *gun, *target);
        if (result.status == Status::Ready) {
            if (!contact)
                contact.emplace(world, 0.f);
            const auto cover = ProjectileCover(world);
            TacticalArchery archery(world, *contact, cover);
            auto obstruction = RegimentFireStatus::Blocked;
            if (!firing || !archery.PickManualGun(*gun, *target, battery->team, &obstruction).target)
                result.status = obstruction == RegimentFireStatus::ImpossibleShot ? Status::ImpossibleShot : Status::Blocked;
            else {
                result.canister = result.distance_m <= FieldGunCanisterRangeM;
                result.travel_ticks = ProjectileFlightTicks(Distance(gun->pose.position, result.point), gun->weapon.projectile_speed_mps,
                                                            result.canister);
            }
        }
    }
    return result;
}

std::vector<FireSectorSegment> SampleFireSector(const World &world, const RegimentState &regiment,
                                                unsigned rays_per_side, unsigned samples) {
    if (regiment.panic || IsDeploying(world, regiment) || regiment.fire_discipline == FireDiscipline::Cease || samples == 0)
        return {};
    rays_per_side = std::min(rays_per_side, 24u);
    samples = std::min(samples, 64u);
    const auto front = regiment.pose.position + Forward(regiment.pose.yaw) *
                       (.5f * Footprint(regiment).depth_m);
    const UnitState *shooter = nullptr;
    float closest{};
    for (auto id : regiment.units) {
        const auto *unit = FindUnit(world, id);
        if (!unit || !unit->alive || (!unit->archer && !unit->ranged_attack) || unit->dagger_drawn ||
            FiringWeapon(*unit).range <= 0 || !HasProjectileAmmunition(world, *unit) ||
            !CanFireFromRank(world, *unit, &regiment))
            continue;
        const float distance = Distance(unit->pose.position, front);
        if (!shooter || distance < closest) {
            shooter = unit;
            closest = distance;
        }
    }
    if (!shooter)
        return {};
    const LocalMelee melee(world, 0.f);
    const auto cover = ProjectileCover(world);
    TacticalArchery archery(world, melee, cover);
    std::vector<FireSectorSegment> segments;
    segments.reserve((rays_per_side * 2 + 1) * samples);
    const float step = MaxProjectileRange(world, *shooter, regiment.fire_discipline) / float(samples);
    for (int ray = -int(rays_per_side); ray <= int(rays_per_side); ++ray) {
        const float half_arc = IsSiegeEngine(shooter->platform) ? 45.f : 55.f;
        const float angle = FiringSectorYaw(world, *shooter, &regiment) +
            (half_arc * Pi / 180.f) * float(ray) / float(std::max(1u, rays_per_side));
        const auto direction = Forward(angle);
        auto previous = shooter->pose.position;
        for (unsigned sample = 1; sample <= samples; ++sample) {
            auto point = shooter->pose.position + direction * (step * float(sample));
            if (world.scenario.fortress)
                point.z = world.scenario.fortress->center.z;
            segments.push_back({previous, point, archery.Preview(*shooter, point,
                std::max(.35f, .5f * step), regiment.team, regiment.fire_discipline)});
            previous = point;
        }
    }
    return segments;
}
uint32_t RangedPhase(UnitId unit, RegimentId regiment, uint32_t cohorts) {
    return CohortPhase(unit.value, regiment, cohorts);
}
float HitProbability(float base, float skill, float distance, float range) {
    return range > 0 ? std::clamp(base * skill * (1 - distance / range), 0.f, 1.f) : 0;
}
namespace {
bool TestudoShields(const World &world, const UnitState &shooter, const UnitState &defender) {
    const auto *regiment = FindRegiment(world, defender.regiment);
    if (!regiment || regiment->formation.shape != FormationShape::Testudo || regiment->panic ||
        regiment->disordered || !IsAtFormationPost(*regiment, defender) ||
        shooter.platform != BattlePlatform::None || UsesGunpowder(shooter.ranged_weapon) ||
        shooter.ranged_weapon == RangedWeapon::Arcane)
        return false;
    const auto incoming = Ground(shooter.pose.position - defender.pose.position);
    return Dot(Forward(regiment->pose.yaw), incoming) >= -.5f * Length(incoming);
}

class AttackAspects {
  public:
    explicit AttackAspects(const World &world) : world_(world) {}

    AttackAspect Classify(const UnitState &attacker, const UnitState &defender) {
        if (OnSiegeDeck(attacker) || OnSiegeDeck(defender))
            return AttackAspect::Front;
        const auto *regiment = FindRegiment(world_, defender.regiment);
        const bool attached = regiment && HoldsFormationPosition(defender);
        const bool outward = attached && HasOutwardRanks(regiment->formation.shape)
            && !regiment->panic && !regiment->disordered && IsAtFormationPost(*regiment, defender);
        const float yaw = outward ? defender.slot.yaw : attached ? regiment->pose.yaw : defender.pose.yaw;
        const auto forward = Forward(yaw);
        const auto offset = Ground(attacker.pose.position - defender.pose.position);
        constexpr float cosine_sector = .70710678f;
        const float edge = Length(offset) * cosine_sector;
        const float facing = Dot(offset, forward);
        if (facing >= edge)
            return AttackAspect::Front;
        if (!attached || outward)
            return facing <= -edge ? AttackAspect::Rear : AttackAspect::Flank;

        // A diagonal blow against one fighter inside a frontage is still frontal
        // at formation scale. Confirm that the attacker has passed an occupied edge.
        const auto &bounds = Bounds(*regiment);
        const Vec3 relative = attacker.pose.position - regiment->pose.position;
        const float depth = Dot(relative, forward);
        const float lateral = Dot(relative, Right(yaw));
        const float radius = regiment->formation.body_radius_m;
        if (depth > bounds.front + radius)
            return AttackAspect::Front;
        if (facing <= -edge && depth < bounds.rear - radius)
            return AttackAspect::Rear;
        if (lateral >= bounds.left - radius && lateral <= bounds.right + radius)
            return AttackAspect::Front;

        // In a head-on engagement, an overhanging file is still attacking the
        // front while its fighter remains ahead of the defender's front rank.
        // Once the individual passes that line, the regiment's facing no longer
        // determines whether the strike came from the flank.
        if (depth > bounds.front && HoldsFormationPosition(attacker)) {
            const auto *attacking = FindRegiment(world_, attacker.regiment);
            if (attacking && Dot(Forward(attacking->pose.yaw), forward) <= -cosine_sector)
                return AttackAspect::Front;
        }
        return AttackAspect::Flank;
    }

  private:
    bool OnSiegeDeck(const UnitState &unit) const {
        const auto point = unit.pose.position;
        const auto &fort = world_.scenario.fortress;
        if (!fort || point.z <= fort->center.z + .18f)
            return false;
        if (const auto *regiment = FindRegiment(world_, unit.regiment);
            regiment && regiment->flight_altitude != FlightAltitude::Ground)
            return false;
        if (FortressDeckMeleePath(world_, point, point))
            return true;
        return std::ranges::any_of(world_.siege_towers, [&](const SiegeTowerState &tower) {
            return std::ranges::find(tower.passengers, unit.id) != tower.passengers.end() ||
                   std::ranges::find(tower.boarders, unit.id, &SiegeTowerBoarder::unit) != tower.boarders.end();
        });
    }

    struct Frontage {
        float front, rear, left, right;
    };

    const Frontage &Bounds(const RegimentState &regiment) {
        if (frontages_.empty())
            frontages_.resize(world_.regiments.size());
        auto &cached = frontages_[&regiment - world_.regiments.data()];
        if (!cached) {
            const auto forward = Forward(regiment.pose.yaw);
            const auto right = Right(regiment.pose.yaw);
            for (const auto id : regiment.units) {
                const auto *unit = FindUnit(world_, id);
                if (!unit || !HoldsFormationPosition(*unit))
                    continue;
                const auto offset = unit->pose.position - regiment.pose.position;
                const float depth = Dot(offset, forward);
                const float lateral = Dot(offset, right);
                if (!cached)
                    cached = Frontage{depth, depth, lateral, lateral};
                else {
                    cached->front = std::max(cached->front, depth);
                    cached->rear = std::min(cached->rear, depth);
                    cached->left = std::min(cached->left, lateral);
                    cached->right = std::max(cached->right, lateral);
                }
            }
            if (!cached)
                cached = Frontage{};
        }
        return *cached;
    }

    const World &world_;
    std::vector<std::optional<Frontage>> frontages_;
};
} // namespace

AttackAspect ClassifyAttackAspect(const World &world, const UnitState &attacker,
                                  const UnitState &defender) {
    return AttackAspects(world).Classify(attacker, defender);
}

UnitId SelectPersonalCombatShoveTarget(const World &w, const UnitState &source, UnitId preferred, float yaw) {
    const LocalMelee contact(w, 0.f);
    const auto viable = [&](const UnitState &target) {
        return IsOrdinaryFootCombatant(w, target) && !target.jump_started_tick &&
            !(MagicModifiers(w, target.regiment, target.id).flags & 8) &&
            target.personal_combat.stagger_until <= w.tick + 1 &&
            Distance(source.pose.position, target.pose.position) <= PersonalShoveRangeM &&
            ValidControlledMeleeTarget(w, source, target, yaw, &contact, PersonalShoveRangeM);
    };
    if (const auto *target = FindUnit(w, preferred); target && viable(*target))
        return preferred;
    UnitId best{};
    std::pair<float, UnitId> nearest;
    for (const auto &candidate : w.units) {
        if (!viable(candidate))
            continue;
        const auto rank = std::pair{Distance(source.pose.position, candidate.pose.position), candidate.id};
        if (!best || rank < nearest) {
            nearest = rank;
            best = candidate.id;
        }
    }
    return best;
}

namespace {
Tick PersonalStrikeWindup(PersonalCombatResult result) {
    if (result == PersonalCombatResult::HeavyStrike)
        return PersonalHeavyWindup;
    return result == PersonalCombatResult::CounterStrike ? PersonalCounterWindup : PersonalLightWindup;
}

Tick PersonalStrikeRecovery(PersonalCombatResult result) {
    if (result == PersonalCombatResult::HeavyStrike)
        return PersonalHeavyRecovery;
    return result == PersonalCombatResult::CounterStrike ? PersonalCounterRecovery : PersonalLightRecovery;
}

float PersonalStrikePower(const World &w, const UnitState &unit, PersonalCombatResult result) {
    return (result == PersonalCombatResult::HeavyStrike ? PersonalHeavyPower : 1.f) *
        (w.tick < unit.personal_combat.cry_until ? PersonalCryPower : 1.f);
}

void AppendPersonalStrike(const World &w, const LocalMelee *contact, std::vector<BattleEvent> &out) {
    const auto *officer = FindUnit(w, w.controlled);
    if (!officer)
        return;
    const auto &strike = officer->personal_combat.queued_strike;
    if (!IsPersonalStrike(strike.result) || !EligibleForPersonalCombat(w, *officer))
        return;
    std::optional<LocalMelee> fallback;
    if (!contact) {
        fallback.emplace(w, 0.f);
        contact = &*fallback;
    }
    const auto *target = PersonalStrikeTarget(w, *officer, strike, *contact);
    BattleEvent event{{w.next_event_id + out.size()}, w.tick, EventKind::AttackLaunched,
                      officer->id, target ? target->id : UnitId{}, officer->regiment, 0.f, "personal melee"};
    event.due_tick = w.tick + w.MeleeTicks(PersonalStrikeWindup(strike.result));
    event.personal_result = strike.result;
    event.personal_side = strike.side;
    if (target) {
        auto weapon = officer->weapon;
        weapon.damage *= PersonalStrikePower(w, *officer, strike.result);
        event.hit = PassesD20Attack(w, *officer, *target, false, RoutForfeitsMeleeDefense(w, *target));
        event.aspect = ClassifyAttackAspect(w, *officer, *target);
        event.amount = w.scenario.rules.regiment_tactics
            ? MeleeDamage(w, *officer, *target, weapon, event.aspect, false, false, false, 0.f)
            : EffectiveMonsterKind(*officer) == MonsterKind::Dragon ? DragonDamage(weapon.damage, *target)
            : std::max(0.f, weapon.damage - target->armour);
    }
    out.push_back(std::move(event));
}
} // namespace

void BuildCombatEvents(const World &w, std::vector<BattleEvent> &out, uint64_t *checks) {
    std::optional<LocalMelee> contact;
    if (w.scenario.rules.local_melee)
        contact.emplace(w, 0.f);
    BuildCombatEvents(w, out, checks, contact ? &*contact : nullptr);
}
void BuildCombatEvents(const World &w, std::vector<BattleEvent> &out, uint64_t *checks,
                       const LocalMelee *contact, std::span<const UnitId> moving_siege) {
    BuildCombatEvents(w, out, checks, contact, moving_siege, nullptr);
}
void BuildCombatEvents(const World &w, std::vector<BattleEvent> &out, uint64_t *checks,
                       const LocalMelee *contact, std::span<const UnitId> moving_siege,
                       const Command *field_gun_shot, StepProfile *profile) {
    BuildCombatEvents(w, out, checks, contact, moving_siege, field_gun_shot, profile, nullptr);
}
void BuildCombatEvents(const World &w, std::vector<BattleEvent> &out, uint64_t *checks,
                       const LocalMelee *contact, std::span<const UnitId> moving_siege,
                       const Command *field_gun_shot, StepProfile *profile, FinalGroundIndex *final_positions) {
    out.clear();
    AppendPersonalStrike(w, contact, out);
    std::optional<int32_t> first_team;
    bool enemies = false;
    for (const auto &r : w.regiments)
        if (!r.units.empty()) {
            if (!first_team)
                first_team = r.team;
            else if (*first_team != r.team) {
                enemies = true;
                break;
            }
        }
    if (!enemies && first_team)
        if (const auto defenders = LivingCourtyardArmyCommand(w))
            enemies = *defenders != *first_team;
    if (!enemies)
        return;
    const bool tactics = w.scenario.rules.regiment_tactics;
    const GarrisonPhases phases(w);
    AttackAspects aspects(w);
    const auto *hill = w.scenario.hill ? &*w.scenario.hill : nullptr;
    struct Shooter {
        size_t index;
        const RegimentState *regiment;
        int32_t team;
        bool projectile;
        bool manual = false;
    };
    const auto *officer = FindUnit(w, w.controlled);
    const auto presence = GetOfficerPresence(w);
    const RegimentId battery = officer && officer->platform == BattlePlatform::None &&
                                        CanCommandRegiment(w, officer->id, officer->regiment)
                                    ? officer->regiment : RegimentId{};
    const auto *manual_target = battery && field_gun_shot && field_gun_shot->unit == w.controlled
                                    ? FindUnit(w, field_gun_shot->target) : nullptr;
    std::vector<Shooter> shooters;
    std::optional<Shooter> manual_shooter;
    float closest_gun = FieldGunOfficerReachM;
    struct ShooterAvailability {
        const RegimentState *regiment;
        bool projectile, alternate_ready, releasing_volley;
        Tick ready;
    };
    // Both paths apply the same participation gates. The diagnostic query
    // checks target eligibility while disregarding weapon cooldown and its cohort.
    const auto classify_shooter = [&](const UnitState &u, bool ignore_cooldown) -> std::optional<ShooterAvailability> {
        const bool tower_archer = u.alive && u.archer && IsSiegeTowerArcher(w, u.id);
        if (!ParticipatesInCombat(w, u, tower_archer) || u.personal_combat.stagger_until > w.tick)
            return std::nullopt;
        // A closed rank can prevent use of the secondary weapon while still allowing a melee strike.
        const auto *secondary_regiment = u.ranged_attack ? FindRegiment(w, u.regiment) : nullptr;
        const bool may_volley = w.scenario.rules.local_player_signals && (u.archer || u.ranged_attack) && IsVolleyShooter(u);
        const auto *volley_regiment = may_volley ? (u.ranged_attack ? secondary_regiment : FindRegiment(w, u.regiment))
                                                : nullptr;
        const bool volley_shooter = volley_regiment && HasOfficerOrder(w, *volley_regiment, OfficerOrderAction::Volley);
        const bool releasing_volley = volley_shooter &&
            w.tick - volley_regiment->officer_order.started_tick == OfficerVolleyPreparationTicks;
        // A scheduled kneeling shot already under way keeps its original timing.
        const bool holding_volley = volley_shooter && !releasing_volley && u.kneeling_fire_tick != w.tick;
        const bool passing_overhead = secondary_regiment && secondary_regiment->autonomous_single_figure &&
            secondary_regiment->flight_capable && u.pose.position.z > FlightHeight(FlightAltitude::Low);
        const bool alternate_available = u.ranged_attack && u.ammunition_remaining &&
            !passing_overhead && !holding_volley &&
            (ignore_cooldown || (u.ranged_ready_tick <= w.tick &&
             (releasing_volley || RangedReadyThisTick(w, u, u.ranged_ready_tick, phases.key(u, secondary_regiment))))) &&
            CanFireFromRank(w, u, secondary_regiment) &&
            (!contact || !u.regiment || contact->RangedTargetAllowed(u, false));
        if ((!ignore_cooldown && !alternate_available && u.ready_tick > w.tick &&
             (!u.archer || u.dagger_ready_tick > w.tick)) ||
            (contact && !tower_archer && !contact->CanAcquire(u) &&
             !(u.platform == BattlePlatform::Catapult && IsSiegeAttacker(w, UnitTeam(w, u)))))
            return std::nullopt;
        const auto *r = u.ranged_attack ? secondary_regiment : may_volley ? volley_regiment : FindRegiment(w, u.regiment);
        if (r && (r->panic || IsDeploying(w, *r) ||
                  (r->march_corridor && r->march_corridor->forming && !r->melee_engaged)))
            return std::nullopt;
        const bool siege = IsSiegeEngine(u.platform);
        const bool assault = !tower_archer && r && r->order && r->order->status == OrderStatus::Active &&
            r->order->type == OrderType::MeleeAssault && !u.skirmisher && !siege;
        const bool dagger = !tower_archer && (contact ? contact->DaggerDrawn(u) : assault && u.archer);
        if (siege && (dagger || std::ranges::binary_search(moving_siege, u.id)))
            return std::nullopt;
        if (u.platform == BattlePlatform::FieldGun && !FieldGunCanFireWhenStationary(w, u))
            return std::nullopt;
        if (assault && u.archer && !dagger)
            return std::nullopt;
        const bool alternate_ready = alternate_available && !assault;
        const bool projectile = (u.archer && !dagger) || alternate_ready;
        if (projectile && holding_volley)
            return std::nullopt;
        if (projectile && releasing_volley && CanKneelToFire(w, u, r) && u.kneeling_fire_tick != w.tick)
            return std::nullopt; // This figure did not complete its kneeling windup with the volley.
        if (projectile && u.kneeling_fire_tick && u.kneeling_fire_tick != w.tick)
            return std::nullopt;
        const Tick ready = alternate_ready ? u.ranged_ready_tick : dagger ? u.dagger_ready_tick : u.ready_tick;
        if ((!ignore_cooldown && ready > w.tick) ||
            (projectile && (!HasProjectileAmmunition(w, u) || (!tower_archer && !CanFireFromRank(w, u, r)))))
            return std::nullopt;
        return ShooterAvailability{r, projectile, alternate_ready, releasing_volley, ready};
    };

    if (auto *observer = command::CurrentExecutionObserver()) {
        std::vector<Obstacle> reach_cover;
        std::optional<LocalMelee> reach_contact;
        std::optional<TacticalArchery> reach_archery;
        std::optional<SpatialIndex> reach_melee_index;
        for (const auto &regiment : w.regiments) {
            if (!observer->Tracks(regiment.id))
                continue;
            for (const auto id : regiment.units) {
                const auto *unit = FindUnit(w, id);
                if (!unit || unit->control == ControlMode::PlayerControlled || IsSiegeEngine(unit->platform))
                    continue;
                const auto availability = classify_shooter(*unit, true);
                if (!availability) {
                    observer->CombatReach(regiment.id, {}, unit->archer || unit->ranged_attack.has_value());
                    continue;
                }
                if (!availability->projectile || unit->ranged_attack) {
                    const UnitState *target = nullptr;
                    if (contact) {
                        target = contact->StrikeTarget(*unit, regiment.team);
                    } else {
                        if (!reach_melee_index) {
                            std::vector<UnitPosition> positions;
                            for (size_t j = 0; j < w.units.size(); ++j) {
                                const auto &candidate = w.units[j];
                                if (candidate.alive && !IsTimeSuspended(w, candidate.regiment, candidate.id))
                                    positions.push_back({candidate.id, candidate.pose.position, UnitTeam(w, candidate), j});
                            }
                            reach_melee_index.emplace();
                            reach_melee_index->Rebuild(positions);
                        }
                        const float range = unit->archer ? DaggerWeapon(*unit).range : unit->weapon.range;
                        if (auto nearest = reach_melee_index->FindNearestEnemy(unit->pose.position, range,
                                regiment.team, nullptr, w.scenario.obstacles))
                            target = &w.units[nearest->payload_index];
                    }
                    const bool deck_path = target &&
                        (contact || FortressMeleePath(w, unit->pose.position, target->pose.position));
                    if (!availability->projectile || deck_path) {
                        const bool reachable = deck_path && !IsTimeSuspended(w, target->regiment, target->id) &&
                            !MeleeAltitudeSeparates(w, *unit, *target);
                        observer->CombatReach(regiment.id, reachable ? target->id : UnitId{}, false);
                        continue;
                    }
                }
                const auto *r = availability->regiment;
                if (!tactics && !w.scenario.fortress && !ElevatedWallBow(*unit, r) && !IsMusket(*unit) &&
                    !UsesDirectedFire(*unit, r) && !availability->releasing_volley)
                    continue; // Basic projectile targeting has no reach probe.
                const bool holds_fire = UsesDirectedFire(*unit, r) &&
                    (r->fire_discipline == FireDiscipline::Cease ||
                     ActiveFireDesignation(r).mode == RegimentFireMode::TargetArea);
                const UnitState *target = nullptr;
                if (!holds_fire) {
                    if (!reach_archery) {
                        reach_cover = ProjectileCover(w);
                        if (!contact)
                            reach_contact.emplace(w, 0.f);
                        reach_archery.emplace(w, contact ? *contact : *reach_contact, reach_cover);
                    }
                    target = reach_archery->Pick(*unit, r, regiment.team, nullptr).target;
                }
                observer->CombatReach(regiment.id, target ? target->id : UnitId{}, true);
            }
        }
    }

    for (size_t i = 0; i < w.units.size(); ++i) {
        const auto &u = w.units[i];
        const auto availability = classify_shooter(u, false);
        if (!availability)
            continue;
        const auto [r, projectile, alternate_ready, releasing_volley, ready] = *availability;
        if (battery && u.regiment == battery && u.platform == BattlePlatform::FieldGun) {
            if (manual_target && projectile &&
                (!field_gun_shot->order.target_unit || field_gun_shot->order.target_unit == u.id)) {
                const float officer_distance = Distance(officer->pose.position, u.pose.position);
                if (officer_distance <= closest_gun &&
                    FieldGunTargetGeometry(w, u, *manual_target) == ManualFieldGunStatus::Ready &&
                    (!manual_shooter || officer_distance < closest_gun)) {
                    closest_gun = officer_distance;
                    manual_shooter = Shooter{i, r, r->team, true, true};
                }
            }
            if (!r->manual_fire_control && !r->staff_fire_target)
                continue;
        }
        if (projectile && !alternate_ready && !releasing_volley && !RangedReadyThisTick(w, u, ready, phases.key(u, r)))
            continue;
        shooters.push_back({i, r, r ? r->team : u.independent_team, projectile});
    }
    if (manual_shooter)
        shooters.push_back(*manual_shooter);
    if (shooters.empty())
        return;
    const auto projectile_cover = ProjectileCover(w);
    const bool need_index = std::any_of(shooters.begin(), shooters.end(), [&](auto s) {
        const auto &u = w.units[s.index];
        return (u.control != ControlMode::PlayerControlled || (s.regiment && AttachedInfantry(*s.regiment))) &&
               !contact && (!s.projectile || u.ranged_attack);
    });
    const bool need_basic_index = std::any_of(shooters.begin(), shooters.end(), [&](auto s) {
        const auto &u = w.units[s.index];
        return s.projectile && u.control != ControlMode::PlayerControlled && !tactics && !w.scenario.fortress &&
            !ElevatedWallBow(u, s.regiment) && !IsSiegeEngine(u.platform) && !IsMusket(u) &&
            !UsesDirectedFire(u, s.regiment) && !VolleyRelease(w, s.regiment, u);
    });
    const bool need_screen_index = !tactics && contact && !w.scenario.rules.formed_fire_on_skirmishers &&
        std::any_of(shooters.begin(), shooters.end(), [&](auto s) { return s.projectile && w.units[s.index].skirmisher; });
    std::optional<LocalMelee> ranged_contact;
    std::optional<TacticalArchery> archery;
    if (std::ranges::any_of(shooters, [&](auto s) {
            const auto &u = w.units[s.index];
            return s.projectile && (tactics || w.scenario.fortress || ElevatedWallBow(u, s.regiment) ||
                                    IsSiegeEngine(u.platform) || IsMusket(u) ||
                                    (u.dragon_body_wound_limit && u.control == ControlMode::PlayerControlled &&
                                     u.attack_target) ||
                                    UsesDirectedFire(u, s.regiment) || VolleyRelease(w, s.regiment, u));
        })) {
        if (!contact)
            ranged_contact.emplace(w, 0.f);
        archery.emplace(w, contact ? *contact : *ranged_contact, projectile_cover, final_positions);
    }
    SpatialIndex index, basic_index, screen_index;
    std::vector<size_t> basic_candidates;
    if (need_index || need_basic_index) {
        std::vector<UnitPosition> positions, basic_positions, screen_positions;
        if (need_index)
            positions.reserve(w.units.size());
        if (need_basic_index)
            basic_positions.reserve(w.units.size());
        if (need_screen_index)
            screen_positions.reserve(w.units.size());
        for (size_t i = 0; i < w.units.size(); ++i) {
            const auto &u = w.units[i];
            if (!u.alive || IsTimeSuspended(w, u.regiment, u.id))
                continue;
            UnitPosition point{u.id, u.pose.position, UnitTeam(w, u), i};
            if (!contact || contact->RangedTargetAllowed(u, false)) {
                if (need_index)
                    positions.push_back(point);
                if (need_basic_index) {
                    point.position = Ground(point.position);
                    basic_positions.push_back(point);
                }
            }
            if (need_screen_index && contact->RangedTargetAllowed(u, true))
                screen_positions.push_back({point.id, Ground(point.position), point.team, point.payload_index});
        }
        if (need_index)
            index.Rebuild(positions);
        if (need_basic_index)
            basic_index.Rebuild(basic_positions);
        if (need_screen_index)
            screen_index.Rebuild(screen_positions);
    }
    std::vector<std::optional<RangedAim>> parallel_aims;
    constexpr size_t MinUnitsForParallelAim = 2048;
    constexpr size_t AimsPerWorker = 80;
    constexpr size_t MaxAimWorkers = 4;
    if (archery && w.units.size() >= MinUnitsForParallelAim && shooters.size() >= 2 * AimsPerWorker) {
        std::vector<size_t> independent_aims;
        for (size_t i = 0; i < shooters.size(); ++i) {
            const auto &shooter = shooters[i];
            const auto &u = w.units[shooter.index];
            if (shooter.projectile && u.platform == BattlePlatform::None && !u.ranged_attack &&
                !IsMusket(u) && !UsesDirectedFire(u, shooter.regiment) &&
                (tactics || w.scenario.fortress || ElevatedWallBow(u, shooter.regiment)))
                independent_aims.push_back(i);
        }
        const auto workers = std::min({MaxAimWorkers, size_t(std::thread::hardware_concurrency()),
                                       independent_aims.size() / AimsPerWorker});
        if (workers > 1) {
            parallel_aims.resize(shooters.size());
            std::array<uint64_t, MaxAimWorkers> aim_checks{};
            const auto search = [&](size_t worker, TacticalArchery &queries) {
                for (size_t j = worker; j < independent_aims.size(); j += workers) {
                    const auto i = independent_aims[j];
                    const auto &shooter = shooters[i];
                    const auto &u = w.units[shooter.index];
                    const auto *regiment = tactics || ElevatedWallBow(u, shooter.regiment) ? shooter.regiment : nullptr;
                    parallel_aims[i] = queries.Pick(u, regiment, shooter.team, checks ? &aim_checks[worker] : nullptr);
                }
            };
            // Stride across the shooter order so nearby regiments with similar search costs are spread across workers.
            // Shared musket-file aims and all launch, roll and event-ID handling stay in shooter order below.
            const auto run = [&](size_t worker) {
                if (!worker)
                    search(0, *archery);
                else
                    archery->SearchWithWorkerScratch([&](auto &queries) { search(worker, queries); });
            };
#ifdef _MSC_VER
            // MSVC runs parallel algorithms on the system thread pool and waits for callbacks before returning.
            const std::array<size_t, MaxAimWorkers> ids{0, 1, 2, 3};
            std::for_each(std::execution::par, ids.begin(), ids.begin() + workers, run);
#else
            {
                std::array<std::jthread, MaxAimWorkers - 1> children;
                for (size_t worker = 1; worker < workers; ++worker)
                    children[worker - 1] = std::jthread(run, worker);
                run(0);
            }
#endif
            if (checks)
                for (size_t worker = 0; worker < workers; ++worker)
                    *checks += aim_checks[worker];
        }
    }
    for (size_t shooter_index = 0; shooter_index < shooters.size(); ++shooter_index) {
        const auto &shooter = shooters[shooter_index];
        const auto &u = w.units[shooter.index];
        const bool siege = IsSiegeEngine(u.platform);
        RangedAim aim;
        if (shooter.projectile && !w.siege_towers.empty() && IsFortressBallista(w, u, shooter.regiment) &&
            u.control != ControlMode::PlayerControlled && shooter.regiment->fire_discipline != FireDiscipline::Cease &&
            !IsFireDesignation(ActiveFireDesignation(shooter.regiment).mode)) {
            uint32_t target = 0;
            const auto discipline = shooter.regiment->fire_discipline;
            float nearest = MaxProjectileRange(w, u, discipline);
            const auto forward = Forward(FiringSectorYaw(w, u, shooter.regiment));
            const auto from = u.pose.position;
            for (size_t i = 0; i < w.siege_towers.size(); ++i) {
                const auto &tower = w.siege_towers[i];
                if (!tower.remaining_hits)
                    continue;
                const auto point = SiegeTowerAimPoint(tower);
                const auto delta = Ground(point - from);
                const float distance = Length(delta);
                if (distance > nearest || distance > ProjectileRange(w, u, point, discipline) ||
                    (target && distance == nearest) ||
                    Dot(forward, delta) < distance * SiegeArcCosine ||
                    !FortressAllowsShot(w, from, point) ||
                    (w.scenario.hill && !HillHasLineOfSight(*w.scenario.hill, from, point)) ||
                    std::ranges::any_of(projectile_cover, [&](const Obstacle &area) {
                        // The deck rules already handle the launch tower's stonework.
                        // Keep other scenery in the bolt's path as projectile cover.
                        const bool own_footprint = from.x >= area.min_x && from.x <= area.max_x &&
                            from.y >= area.min_y && from.y <= area.max_y;
                        return !own_footprint && EvaluateTerrainShot(from, point, std::span(&area, 1)).blocked;
                    }))
                    continue;
                target = uint32_t(i + 1);
                nearest = distance;
            }
            if (target) {
                constexpr uint64_t TowerHitSalt = 0x544f574552484954ull;
                constexpr int hit_thresholds[]{18, 14, 12};
                const auto point = SiegeTowerAimPoint(w.siege_towers[target - 1]);
                BattleEvent bolt;
                bolt.id = {w.next_event_id + out.size()};
                bolt.tick = w.tick;
                bolt.kind = EventKind::AttackLaunched;
                bolt.source = u.id;
                bolt.regiment = u.regiment;
                bolt.due_tick = w.tick + ProjectileFlightTicks(Distance(u.pose.position, point),
                                                              u.weapon.projectile_speed_mps, false);
                bolt.reason = "ballista bolt at siege tower";
                bolt.projectile = true;
                bolt.hit = DeterministicD20(w.seed, w.tick, u.id, TowerHitSalt) <=
                    hit_thresholds[BallistaRangeBand(nearest)];
                bolt.aim_point = point;
                bolt.siege_tower = target;
                out.push_back(std::move(bolt));
                continue;
            }
        }
        if (shooter.projectile && u.platform == BattlePlatform::Catapult && shooter.regiment &&
            u.control != ControlMode::PlayerControlled && shooter.regiment->fire_discipline != FireDiscipline::Cease &&
            !(shooter.regiment->manual_fire_control && IsFireDesignation(shooter.regiment->fire_directive.mode))) {
            if (shooter.regiment->manual_fire_control && shooter.regiment->siege_target &&
                !SiegeSegmentIntact(w, shooter.regiment->siege_target))
                continue;
            const bool ordered_section = SiegeSegmentIntact(w, shooter.regiment->siege_target);
            if (archery && !ordered_section && IsSiegeAttacker(w, shooter.team) &&
                CanShiftFromMasonryToDefenders(w))
                aim = archery->Pick(u, shooter.regiment, shooter.team, checks, nullptr, true);
            const auto id = aim.target ? 0 : SelectSiegeTarget(w, u, *shooter.regiment);
            if (id) {
                const Vec3 point = SiegeSegmentAimPoint(w, id);
                BattleEvent stone;
                stone.id = {w.next_event_id + out.size()};
                stone.tick = w.tick;
                stone.kind = EventKind::AttackLaunched;
                stone.source = u.id;
                stone.regiment = u.regiment;
                stone.due_tick = w.tick + ProjectileFlightTicks(Distance(u.pose.position, point),
                                                               w.ShotSpeed(u, u.weapon.projectile_speed_mps), false);
                stone.reason = "catapult stone at fortress";
                stone.projectile = stone.high_arc = true;
                // Fixed masonry is easier to range than a moving target, while
                // the standard seeded shot roll still allows imperfect releases.
                const float accuracy = .84f + .14f * u.weapon.base_accuracy * u.archer_skill;
                stone.hit = Roll(w.seed, w.tick, u.id) < accuracy;
                stone.aim_point = point;
                stone.siege_segment = id;
                out.push_back(std::move(stone));
                continue;
            }
            if (ordered_section)
                continue;
        }
        if (!shooter.manual && manual_shooter && manual_shooter->index == shooter.index)
            continue;
        const bool directed = !shooter.manual && UsesDirectedFire(u, shooter.regiment);
        const bool wall_bow = ElevatedWallBow(u, shooter.regiment);
        const bool releasing_volley = VolleyRelease(w, shooter.regiment, u);
        const bool aimed_fire = tactics || w.scenario.fortress || wall_bow || siege || IsMusket(u) || directed || releasing_volley ||
            (u.dragon_body_wound_limit && u.control == ControlMode::PlayerControlled && u.attack_target);
        const auto *regiment = tactics || siege || directed || wall_bow || releasing_volley ? shooter.regiment : nullptr;
        const bool direct_melee = ControlledMeleeFigure(w, u);
        const auto designation = directed ? ActiveFireDesignation(regiment) : RegimentFireDirective{};
        if (contact && regiment && u.platform == BattlePlatform::ScythedChariot &&
            u.control == ControlMode::FormationControlled && IsAttacking(regiment->ai_action)) {
            if (const auto *victim = contact->ChariotSweepTarget(u, *regiment)) {
                BattleEvent strike;
                strike.id = {w.next_event_id + out.size()};
                strike.tick = w.tick;
                strike.kind = EventKind::AttackLaunched;
                strike.source = u.id;
                strike.target = victim->id;
                strike.regiment = u.regiment;
                strike.aspect = aspects.Classify(u, *victim);
                constexpr float SpeedScytheMultiplier = 5.4f;
                strike.amount = std::max(0.f, SpeedScytheMultiplier * u.weapon.damage *
                                                   AttackStrength(regiment) - victim->armour);
                strike.hit = PassesD20Attack(w, u, *victim, false, RoutForfeitsMeleeDefense(w, *victim));
                strike.due_tick = w.tick + 1;
                strike.reason = ChariotScythe;
                out.push_back(std::move(strike));
                continue;
            }
            if (regiment->waypoint < regiment->route.size())
                continue;
        }
        const auto pick_target = [&](bool projectile, float weapon_range) -> const UnitState * {
            if (archery && projectile && aimed_fire) {
                if (aim.target)
                    return aim.target;
                if (!parallel_aims.empty() && parallel_aims[shooter_index])
                    aim = *parallel_aims[shooter_index];
                else
                    aim = shooter.manual ? archery->PickManualGun(u, *manual_target, shooter.team) :
                                           archery->PickForFile(u, regiment, shooter.team, checks, profile);
                return aim.target;
            }
            if (projectile) {
                if (u.archer_skill <= 0.f)
                    return nullptr;
                const auto viable = [&](const UnitState &target) {
                    if (!target.alive || IsTimeSuspended(w, target.regiment, target.id) ||
                        UnitTeam(w, target) == shooter.team ||
                        (contact && !contact->RangedTargetAllowed(target, u.skirmisher)))
                        return false;
                    const auto from = u.pose.position;
                    const auto to = target.pose.position;
                    const float distance = ProjectileDistance(from, to);
                    const float range = ProjectileRange(w, u, to);
                    const bool terrain_blocked = HasGhostArrows(w, u)
                        ? GhostArrowTerrainShot(from, to, projectile_cover, distance <= FiringWeapon(u).range / 3.f).blocked
                        : !projectile_cover.empty() && !command::HasLineOfSight(from, to, projectile_cover);
                    if (distance > range || terrain_blocked ||
                        (hill && !HillHasLineOfSight(*hill, from, to)) || MagicBlocksShot(w, from, to))
                        return false;
                    const float chance = RangedHitChance(w, u, target, {}, distance, range, false, presence);
                    if (chance <= 0.f)
                        return false;
                    aim.hit_chance = chance;
                    return true;
                };
                if (u.control == ControlMode::PlayerControlled) {
                    const auto *target = FindUnit(w, u.attack_target);
                    return target && viable(*target) ? target : nullptr;
                }
                const auto &targets = u.skirmisher && need_screen_index ? screen_index : basic_index;
                const auto from = Ground(u.pose.position);
                const auto range = MaxProjectileRange(w, u);
                if (const auto nearest = targets.FindNearestEnemy(from, range, shooter.team, checks)) {
                    if (const auto &target = w.units[nearest->payload_index]; viable(target))
                        return &target;
                } else {
                    return nullptr;
                }
                targets.QueryRadiusPayloadsInto(from, range, basic_candidates, shooter.team);
                const UnitState *best = nullptr;
                float nearest = range;
                for (const auto i : basic_candidates) {
                    if (checks)
                        ++*checks;
                    const auto &target = w.units[i];
                    const float distance = ProjectileDistance(from, target.pose.position);
                    if ((!best || std::pair{distance, target.id} < std::pair{nearest, best->id}) && viable(target)) {
                        nearest = distance;
                        best = &target;
                    }
                }
                return best;
            }
            if (u.control == ControlMode::PlayerControlled && (!regiment || !AttachedInfantry(*regiment))) {
                const auto *target = FindUnit(w, u.attack_target);
                const float range = target && contact
                    ? contact->MeleeReach(u, *target, weapon_range) : weapon_range;
                if (target && target->alive && !IsTimeSuspended(w, target->regiment, target->id) &&
                    UnitTeam(w, *target) != shooter.team &&
                    MeleeStrikeDistance(w, u, *target) <= range &&
                    (!contact || contact->CanStrike(u, *target, weapon_range)))
                    return target;
                return nullptr;
            }
            if (contact)
                return contact->StrikeTarget(u, shooter.team);
            if (auto nearest = index.FindNearestEnemy(u.pose.position, weapon_range, shooter.team,
                                                      checks, w.scenario.obstacles))
                return &w.units[nearest->payload_index];
            return nullptr;
        };
        bool projectile = shooter.projectile;
        const UnitState *target = nullptr;
        if (direct_melee) {
            const auto *selected = FindUnit(w, u.attack_target);
            if (!selected)
                continue;
            target = ValidControlledMeleeTarget(w, u, *selected, u.pose.yaw, contact) ? selected :
                ClosestControlledMeleeTarget(w, u, u.pose.yaw, contact);
            if (target) {
                if (u.ready_tick > w.tick)
                    continue;
                projectile = false;
            } else if (!projectile)
                continue;
        } else if (projectile && u.ranged_attack) {
            target = pick_target(false, u.weapon.range);
            if (target && !contact && !FortressMeleePath(w, u.pose.position, target->pose.position))
                target = nullptr;
            if (target) {
                if (u.ready_tick > w.tick)
                    continue;
                projectile = false;
            }
        }
        const auto weapon = projectile ? FiringWeapon(u) : u.archer ? DaggerWeapon(u) : u.weapon;
        if (projectile && directed && regiment->fire_discipline == FireDiscipline::Cease)
            continue;
        if (projectile && designation.mode == RegimentFireMode::TargetArea) {
            if (u.platform != BattlePlatform::FieldGun || !archery)
                continue;
            const auto distance = archery->AreaShotDistance(u, designation.point, shooter.team, regiment->fire_discipline);
            if (!distance)
                continue;
            const bool canister = *distance <= FieldGunCanisterRangeM;
            BattleEvent launch;
            launch.id = {w.next_event_id + out.size()};
            launch.tick = w.tick;
            launch.kind = EventKind::AttackLaunched;
            launch.source = u.id;
            launch.regiment = u.regiment;
            launch.due_tick = w.tick + ProjectileFlightTicks(Distance(u.pose.position, designation.point),
                                                             weapon.projectile_speed_mps, canister);
            launch.reason = canister ? FieldGunCanisterReason : FieldGunRoundShotReason;
            launch.hit = launch.projectile = true;
            launch.aim_point = designation.point;
            launch.projectile_range_m = ProjectileRange(w, u, designation.point, regiment->fire_discipline);
            out.push_back(std::move(launch));
            continue;
        }
        if (!target)
            target = pick_target(projectile, weapon.range);
        if (!target || IsTimeSuspended(w, target->regiment, target->id) ||
            (projectile && HasGhostArrows(w, u) &&
             GhostArrowTerrainShot(u.pose.position, target->pose.position, projectile_cover,
                    Distance(u.pose.position, target->pose.position) <= weapon.range / 3.f).blocked) ||
            (!projectile && (MeleeAltitudeSeparates(w, u, *target) ||
                             (!contact && !FortressMeleePath(w, u.pose.position, target->pose.position)))))
            continue;
        const bool pursuit = tactics && !projectile && regiment &&
                             regiment->pursuit_target == target->regiment &&
                             IsFormationFrontRank(*regiment, u);
        // A possessed rider can gallop independently of the formation's run-up.
        // Measure the actual stride toward this victim, after collision constraints.
        float personal_pace = 0.f;
        if (w.scenario.rules.hero_era == HeroEra::HighMedieval && tactics && contact && !projectile &&
            !pursuit && regiment && !regiment->panic && u.id == w.controlled && IsHorseCavalry(u) &&
            w.tick >= regiment->hero.ready_tick && CavalryImpactGrounded(w, u, *target) &&
            !TerrainForbidsCharge(u.pose.position, target->pose.position, w.scenario.obstacles, false)) {
            const auto delta = Ground(target->pose.position - u.pose.position);
            const auto gap = Length(delta);
            if (gap > .01f)
                personal_pace = std::clamp(contact->ForwardMovement(u, delta * (1.f / gap)) / .25f, 0.f, 1.45f);
        }
        const bool charge_ready = tactics && !projectile && regiment && !pursuit &&
                                  ChargeReady(w, *regiment, u, *target);
        const float charge_pace = personal_pace >= .8f ? personal_pace :
            charge_ready ? MountedChargePace(contact, *regiment, u) : 0.f;
        const bool charge = charge_pace >= .25f;
        if (contact && w.scenario.rules.sustained_melee && !projectile && !pursuit && !charge &&
            regiment && regiment->units.size() > 1 && u.control == ControlMode::FormationControlled &&
            u.platform == BattlePlatform::None && u.troop != UnitTroop::Mounted &&
            target->platform == BattlePlatform::None && target->troop != UnitTroop::Mounted) {
            // Only stagger acquisition. Once in rhythm, use the weapon's normal recovery time.
            constexpr uint32_t InfantryReactionWindow = 6;
            const auto ready = u.archer ? u.dagger_ready_tick : u.ready_tick;
            if (ready == 0 || ready != w.tick) {
                // Vary the opening cohorts between seeds while keeping later retries stable.
                const auto phase_key = ready == 0 ? u.id.value ^ (w.seed * PhaseKeyMultiplier) : u.id.value;
                if (w.tick % InfantryReactionWindow != CohortPhase(phase_key, phases.key(u, regiment), InfantryReactionWindow))
                    continue;
            }
        }
        float distance = Distance(u.pose.position, target->pose.position);
        const auto ballistics = projectile ? MarksmanProfile(u) : MarksmanBallistics{};
        float damage = weapon.damage * ballistics.damage_scale;
        const bool dragon_breath = projectile && IsDragonBreath(u);
        if (projectile) {
            // The profile still distinguishes the force of fire and ice. Both need
            // enough heat or frost to bring down a typical unprotected foot soldier.
            if (dragon_breath)
                damage += 20.f;
            const auto spell_mods = MagicModifiers(w, u.regiment, u.id);
            if (spell_mods.flags & 32768)
                damage *= spell_mods.ranged_accuracy == -1 ? 1.3f : 1.2f;
            if (u.platform == BattlePlatform::Ballista) {
                constexpr float scale[]{1.f, 5.f / 7.f, 3.f / 7.f};
                damage *= scale[BallistaRangeBand(ProjectileDistance(u.pose.position, target->pose.position))];
            }
            if (aim.bow_loft && !spell_mods.time_ghost_arrows)
                damage *= .82f;
        }
        const bool skiff_shot = projectile && target->time_skiff && target->pose.position.z > 0.f;
        const float accuracy_roll = projectile ? Roll(w.seed, w.tick, u.id) : 0.f;
        // Aim and defence describe the same placement of the jet, so a breath
        // uses the accuracy roll for both checks. Other weapons keep separate rolls.
        const int breath_roll = 20 - int(20.f * accuracy_roll);
        // Skiff evasion reduces the attack roll by four. A ground shot tests the hull's defense.
        const bool d20_pass = skiff_shot
            ? PassesAirborneSkiffDefence(w, u, *target,
                dragon_breath ? breath_roll : DeterministicD20(w.seed, w.tick, u.id, 0x443230415454414bull))
            : dragon_breath ? !u.d20 || !target->d20 || breath_roll + u.d20->attack_bonus +
                  MagicModifiers(w, u.regiment, u.id).attack >= DragonBreathDefence(w, *target)
            : PassesD20Attack(w, u, *target, projectile, !projectile && RoutForfeitsMeleeDefense(w, *target));
        const bool hit = (!projectile || accuracy_roll < aim.hit_chance) && d20_pass;
        constexpr uint64_t friendly_fire_roll = 0x564f4c4c4559ull;
        if (hit && aim.friendly &&
            (aim.intercepted || Roll(w.seed, w.tick, u.id, friendly_fire_roll) < .35f)) {
            target = aim.friendly;
            distance = Distance(u.pose.position, target->pose.position);
        }
        BattleEvent e;
        e.id = {w.next_event_id + out.size()};
        e.tick = w.tick;
        e.kind = EventKind::AttackLaunched;
        e.source = u.id;
        e.target = target->id;
        e.regiment = u.regiment;
        // A breath's pending damage is unarmoured so each victim uses its own armour.
        e.amount = dragon_breath ? damage
            : !projectile && EffectiveMonsterKind(u) == MonsterKind::Dragon ? DragonDamage(damage, *target)
            : std::max(0.f, damage - target->armour * ballistics.armour_scale);
        if (projectile && !target->d20 && IsHistoricalInfantryMusket(w, u)) {
            // Vary the damage after armour so clipping cannot raise the mean.
            // The weighted mean multiplier is 1, independent of the hit roll.
            constexpr uint64_t MusketDamageSalt = 0x4d55534b4554444dull;
            constexpr float SevereHitStart = .8f;
            const float impact = Roll(w.seed, w.tick, u.id, MusketDamageSalt);
            e.amount *= impact < SevereHitStart
                ? std::lerp(.5f, 1.2f, impact / SevereHitStart)
                : std::lerp(1.2f, 2.f, (impact - SevereHitStart) / (1.f - SevereHitStart));
        }
        e.projectile = projectile;
        e.hit = hit;
        e.high_arc = aim.arced;
        const bool field_gun = e.projectile && u.platform == BattlePlatform::FieldGun;
        if (field_gun || dragon_breath) {
            const auto discipline = directed ? regiment->fire_discipline : FireDiscipline::AtWill;
            e.projectile_range_m = ProjectileRange(w, u, target->pose.position, discipline);
        }
        const bool canister = field_gun && ProjectileDistance(u.pose.position, target->pose.position) <= FieldGunCanisterRangeM;
        constexpr Tick OfficerStrikeWindup = 9;
        const Tick melee_windup = direct_melee
            ? std::clamp<Tick>(weapon.windup_ticks, 1, u.dragon_body_wound_limit ? 6 : 4)
            : target->id == w.controlled &&
            target->control == ControlMode::PlayerControlled && !charge
            ? std::max(weapon.windup_ticks, OfficerStrikeWindup) : weapon.windup_ticks;
        // Canister resolves on the same simulation step, with the firing geometry from launch.
        const Tick duration = e.projectile ? ProjectileFlightTicks(distance, w.ShotSpeed(u, weapon.projectile_speed_mps), canister)
                                           : w.MeleeTicks(melee_windup);
        e.due_tick = w.tick + duration;
        const std::string_view ranged_reason = canister ? FieldGunCanisterReason :
            field_gun ? FieldGunRoundShotReason : aim.contested ? "risky volley" :
            aim.arced ? "ranged attack (high arc)" : "ranged attack";
        e.reason = e.projectile ? ranged_reason : (u.archer ? "dagger attack" : "melee attack");
        if (tactics || (contact && !e.projectile))
            e.aspect = aspects.Classify(u, *target);
        if (tactics) {
            if (!e.projectile) {
                const auto *defending = FindRegiment(w, target->regiment);
                const bool defended_square = defending && (IsHorseCavalry(u) || (charge && IsElephant(u.platform))) &&
                    SquareResistsCavalry(*defending, u, *target);
                if (defended_square)
                    e.aspect = AttackAspect::Front;
                if (charge)
                    e.reason = "cavalry impact";
                else if (pursuit)
                    e.reason = "pursuit";
                e.amount = MeleeDamage(w, u, *target, weapon, e.aspect, charge, pursuit, defended_square, charge_pace);
                e.reason = MeleeReason(e.reason, e.aspect);
            }
        }
        if (!projectile && direct_melee && u.dragon_body_wound_limit) {
            const auto *second = ClosestControlledMeleeTarget(w, u, u.pose.yaw, contact, target->id);
            out.push_back(e);
            if (second) {
                e.id = {w.next_event_id + out.size()};
                e.target = second->id;
                e.due_tick += 3;
                e.aspect = aspects.Classify(u, *second);
                e.hit = PassesD20Attack(w, u, *second, false, RoutForfeitsMeleeDefense(w, *second));
                e.amount = .6f * (tactics
                    ? MeleeDamage(w, u, *second, weapon, e.aspect, false, false, false, 0.f)
                    : DragonDamage(weapon.damage, *second));
                e.reason = MeleeReason(ControlledDragonSweepReason, e.aspect);
                out.push_back(std::move(e));
            }
        } else if (!projectile && direct_melee &&
                   std::ranges::find(u.equipment, PairedAxesEquipmentId) != u.equipment.end()) {
            out.push_back(e);
            out.back().amount *= .6f;
            e.id = {w.next_event_id + out.size()};
            e.due_tick += 3;
            e.amount *= .4f;
            e.reason = MeleeReason(ControlledOffHandStrikeReason, e.aspect);
            out.push_back(std::move(e));
        } else
            out.push_back(std::move(e));
    }
}
void UpdateKneelingFire(World &world) {
    for (auto &unit : world.units) {
        const auto fire_tick = unit.kneeling_fire_tick;
        if (!fire_tick || unit.platform == BattlePlatform::Catapult)
            continue;
        const bool released_or_cancelled = world.tick > fire_tick;
        if (!CanKneelToFire(world, unit, FindRegiment(world, unit.regiment)) ||
            (released_or_cancelled && (world.tick - fire_tick >= KneelingFireRecoveryTicks ||
                                       unit.ready_tick <= fire_tick)))
            unit.kneeling_fire_tick = 0;
    }
}

void PrepareKneelingFire(World &world, std::vector<BattleEvent> &launches) {
    std::erase_if(launches, [&](const BattleEvent &launch) {
        if (!launch.projectile)
            return false;
        auto &unit = *FindUnit(world, launch.source);
        if (unit.kneeling_fire_tick && unit.kneeling_fire_tick == world.tick)
            return false;
        if (!CanKneelToFire(world, unit, FindRegiment(world, unit.regiment)))
            return false;
        unit.kneeling_fire_tick = world.tick + KneelingFireWindupTicks;
        return true;
    });
}

struct DragonWoundResult {
    std::string_view location;
    bool lethal{};
};

static DragonWoundResult RecordDragonWound(const World &world, UnitState &victim, EventId cause) {
    if (!victim.dragon_body_wound_limit)
        return {};
    constexpr uint64_t WoundSalt = 0x445241474F4Eull;
    const auto location = DeterministicD20(world.seed, world.tick, victim.id, WoundSalt ^ cause.value);
    auto &wounds = victim.dragon_wounds;
    if (location == 1) {
        wounds.head = 1;
        return {"dragon head", true};
    }
    if (location >= 11 && location <= 13 && wounds.forelegs < 2) {
        ++wounds.forelegs;
        return {"dragon foreleg"};
    }
    if (location >= 14 && location <= 18 && wounds.wings < 2) {
        ++wounds.wings;
        return {"dragon wing", wounds.wings == 2 && victim.pose.position.z > 0.f};
    }
    if (location >= 19 && !wounds.tail) {
        wounds.tail = 1;
        return {"dragon tail"};
    }
    ++wounds.torso;
    return {"dragon torso", wounds.torso >= victim.dragon_body_wound_limit};
}

static void AppendDragonWound(std::string &reason, const DragonWoundResult &wound) {
    if (!wound.location.empty()) {
        reason += " (";
        reason += wound.location;
        reason += ')';
    }
}

static float LowerCombatCorpse(const World &w, UnitState &unit) {
    const auto in_air = unit.pose.position;
    auto landing = Ground(in_air);
    if (const auto &fort = w.scenario.fortress) {
        const auto consider_deck = [&](float height) {
            if (height <= landing.z || height > in_air.z)
                return;
            const Vec3 point{in_air.x, in_air.y, height};
            if (CanStandOnFortressDeck(w, point))
                landing = point;
        };
        consider_deck(fort->center.z + fort->walk_height);
        consider_deck(MarchFortressTowerWalkHeight(*fort));
        consider_deck(MarchFortressGateWalkHeight(*fort));
        for (const auto &deck : MarchAuxiliaryFortressDecks(*fort))
            consider_deck(deck.center.z);
    }
    unit.pose.position = landing;
    unit.desired_velocity = {};
    return in_air.z - landing.z;
}

static void DropSiegeTowerCorpse(World &w, UnitState &unit, UnitId source, EventId cause,
                                const char *reason = "corpse fell from collapsed siege tower") {
    if (unit.pose.position.z <= 0.f)
        return;
    const float fall_height = LowerCombatCorpse(w, unit);
    if (fall_height > 0.f)
        Emit(w, EventKind::CorpseDropped, source, unit.id, unit.regiment, fall_height, reason, cause);
}

void DropFallenSiegeTowerOccupant(World &w, UnitState &unit, UnitId source, EventId cause) {
    if (ReleaseSiegeTowerOccupant(w, unit.id))
        DropSiegeTowerCorpse(w, unit, source, cause, "corpse fell from siege tower");
}

static bool DragonScalesDeflect(const World &world, const UnitState &victim, const UnitState &source,
                               const PendingAttack &attack) {
    if (victim.time_returned || victim.pose.position.z != 0.f || source.pose.position.z != 0.f ||
        source.platform != BattlePlatform::None || source.troop == UnitTroop::Mounted || source.time_skiff ||
        EffectiveMonsterKind(source) != MonsterKind::None || attack.charge || attack.pursuit ||
        UnitTeam(world, source) == UnitTeam(world, victim) || MagicWerewolfStrikes(world, source) != 1)
        return false;
    if (std::ranges::any_of(world.officers, [&](const auto &officer) { return officer.unit == source.id; }))
        return false;
    // Ordinary foot weapons can injure a grounded dragon without penetrating its scales.
    constexpr uint64_t ScaleSalt = 0x5343414C4553ull;
    return DeterministicD20(world.seed, world.tick, victim.id, ScaleSalt ^ attack.id.value) > 5;
}

static void ApplyCombatCasualty(World &w, UnitState *u, RegimentState *r, UnitId source,
                                EventId cause, AttackAspect aspect, bool projectile) {
    const bool tactics = w.scenario.rules.regiment_tactics;
    const auto presence = tactics && w.controlled == u->id ? GetOfficerPresence(w, u->regiment) : OfficerPresence{};
    const bool witnessed = presence.strength > 0.f && r && std::ranges::any_of(r->units, [&](UnitId id) {
        const auto *member = FindUnit(w, id);
        return member && member != u && member->alive &&
            Distance(member->pose.position, u->pose.position) <= presence.reach_m &&
            !IsTimeSuspended(w, r->id, id);
    });
    RecordMagicCasualty(w, source, *u);
    float fall_height = 0.f;
    if (((r && r->flight_capable) || u->time_skiff) && u->pose.position.z > 0.f) {
        fall_height = LowerCombatCorpse(w, *u);
    }
    u->alive = false;
    u->control = ControlMode::Dead;
    u->dagger_drawn = u->skirmisher = u->skirmisher_returning = u->bypassing = false;
    u->contact_travel = {};
    if (u->jump_started_tick || u->parry_ready_tick || u->personal_combat != PersonalCombatState{})
        ClearPersonalActions(*u);
    if (r) {
        std::erase(r->units, u->id);
        DissolveBrokenMagicCircle(w, *r, w.tick + 1);
        if (r->units.empty()) {
            r->ranged_gap_since = 0;
            DetachFromInfantry(*r);
            for (auto &figure : w.regiments)
                if (AttachedInfantry(figure) == r->id)
                    DetachFromInfantry(figure);
            if (r->fortress_transit) {
                r->fortress_transit.reset();
                r->order->status = OrderStatus::Cancelled;
            }
        } else if (tactics && w.scenario.rules.close_ranged_casualty_gaps &&
                 projectile && !r->ranged_gap_since && !r->loose_skirmish && !r->wall_detachment &&
                 r->formation.shape == FormationShape::Rectangle &&
                 u->troop == UnitTroop::Infantry && u->platform == BattlePlatform::None)
            r->ranged_gap_since = w.tick + 1;
        if (r->units.empty() && r->following_officer)
            ClearRegimentFollowing(w, r->following_officer);
    }
    if (w.controlled == u->id) {
        ClearRegimentFollowing(w, u->id);
        w.controlled = {};
        Emit(w, EventKind::ControlChanged, {}, u->id, u->regiment, 0,
             "controlled unit died");
    }
    Emit(w, EventKind::Died, source, u->id, u->regiment, 0, "unit died", cause,
         aspect, projectile);
    // Both the loss of possession and the casualty are final at this point.
    // Apply the extra pressure once, including deaths after the discipline update.
    if (witnessed)
        r->morale = std::max(0.f, r->morale - presence.DeathMoraleLoss());
    if (fall_height > 0.f)
        Emit(w, EventKind::CorpseDropped, source, u->id, u->regiment, fall_height,
             u->dragon_body_wound_limit ? "fallen dragon landed" : "fallen Pegasus landed");
    DropFallenSiegeTowerOccupant(w, *u, source, cause);
    DropRegimentStandard(w, *u);
}

float MonsterWoundDamage(const World &w, const UnitState &victim) {
    const auto initial = std::ranges::lower_bound(w.scenario.units, victim.id, {}, &UnitSpec::id);
    const float full_health = initial != w.scenario.units.end() && initial->id == victim.id ? initial->health : victim.health;
    // Trolls die after two body wounds. Siege lizards use the same health conversion.
    return .5f * full_health;
}

static void ApplyMagicHit(World &w, UnitId source, UnitState &victim, bool wound_only) {
    if (!victim.alive || (w.outcome == BattleOutcome::Running && IsTimeSuspended(w, victim.regiment, victim.id)))
        return;
    const EventId cause{w.next_event_id};
    const auto wound = RecordDragonWound(w, victim, cause);
    std::string reason = "spell hit";
    AppendDragonWound(reason, wound);
    float amount = victim.health;
    if (wound_only && !wound.lethal) {
        const auto kind = EffectiveMonsterKind(victim);
        if (kind == MonsterKind::Dragon)
            amount = 0.f;
        else if (kind != MonsterKind::None)
            amount = std::min(amount, MonsterWoundDamage(w, victim));
        if (victim.time_returned && kind == MonsterKind::Dragon)
            amount = victim.health;
    }
    Emit(w, EventKind::Hit, source, victim.id, victim.regiment, amount, std::move(reason));
    victim.health -= amount;
    auto *regiment = FindRegiment(w, victim.regiment);
    if (regiment)
        regiment->last_damage_tick = w.tick + 1;
    if (victim.health > 0.f)
        return;
    if (victim.personal_combat != PersonalCombatState{})
        InterruptPersonalCombat(w, victim);
    ApplyCombatCasualty(w, &victim, regiment, source, cause, AttackAspect::Front, false);
    if (regiment && !regiment->units.empty() && !w.scenario.rules.regiment_tactics)
        CloseCasualtyGaps(w, *regiment);
    UpdateBattleOutcome(w);
}

void ApplyStructuralCasualties(World &w, std::span<const UnitId> victims, UnitId source, EventId cause,
                               bool projectile, std::string_view reason) {
    std::set<RegimentId> close_ranks;
    for (const auto id : victims) {
        auto *victim = FindUnit(w, id);
        if (!victim || !victim->alive)
            continue;
        Emit(w, EventKind::Hit, source, id, victim->regiment, victim->health, std::string(reason),
             cause, AttackAspect::Front, projectile);
        victim->health = 0.f;
        auto *regiment = FindRegiment(w, victim->regiment);
        if (regiment)
            regiment->last_damage_tick = w.tick + 1;
        ApplyCombatCasualty(w, victim, regiment, source, cause, AttackAspect::Front, projectile);
        if (regiment && !w.scenario.rules.regiment_tactics)
            close_ranks.insert(regiment->id);
    }
    for (const auto id : close_ranks) {
        auto *regiment = FindRegiment(w, id);
        if (!regiment->units.empty())
            CloseCasualtyGaps(w, *regiment);
    }
}

bool DamageSiegeTower(World &w, uint32_t id, UnitId source, EventId cause) {
    std::vector<UnitId> casualties;
    const bool damaged = MarkSiegeTowerDamage(w, id, source, cause, casualties);
    if (!casualties.empty()) {
        ApplyStructuralCasualties(w, casualties, source, cause, true, "siege tower collapsed");
        for (const auto victim : casualties)
            DropSiegeTowerCorpse(w, *FindUnit(w, victim), source, cause);
        UpdateBattleOutcome(w);
    }
    return damaged;
}

void ApplyMagicLethalHit(World &w, UnitId source, UnitState &victim) {
    ApplyMagicHit(w, source, victim, false);
}

void ApplyMagicWound(World &w, UnitId source, UnitState &victim) {
    ApplyMagicHit(w, source, victim, true);
}

void CommitCombatEvents(World &w, std::span<const BattleEvent> launches) {
    std::optional<LocalMelee> contact;
    if (w.scenario.rules.local_melee)
        contact.emplace(w, 0.f);
    CommitCombatEvents(w, launches, contact ? &*contact : nullptr);
}
void CommitCombatEvents(World &w, std::span<const BattleEvent> launches, const LocalMelee *contact) {
    const UnitId controlled_at_start = w.controlled;
    std::vector<BattleEvent> ordered(launches.begin(), launches.end());
    std::sort(ordered.begin(), ordered.end(), [](auto &a, auto &b) { return a.id < b.id; });
    std::set<RegimentId> charges;
    std::vector<UnitId> smoke_sources;
    std::vector<EventId> canister_launches;
    std::map<EventId, Vec3> area_canister;
    std::vector<EventId> scythe_launches;
    std::vector<PendingAttack> second_strikes;
    std::array<MantletFace, MaxSiegeMantlets + 4> faces;
    size_t face_count = 0;
    const auto add_mantlet = [&](Pose pose) {
        if (face_count < faces.size())
            faces[face_count++] = {pose.position, Forward(pose.yaw), Right(pose.yaw)};
    };
    for (const auto &pose : w.scenario.siege_mantlets)
        add_mantlet(pose);
    for (const auto &mantlet : w.siege_mantlets)
        add_mantlet(mantlet.pose);
    const auto mantlets = std::span(faces).first(face_count);
    for (const auto &e : ordered) {
        if (e.kind != EventKind::AttackLaunched || !e.id || e.id.value <= w.last_launch_id)
            continue;
        auto *u = FindUnit(w, e.source);
        auto *t = FindUnit(w, e.target);
        if (IsPersonalStrike(e.personal_result)) {
            if (!u || !u->alive || u->personal_combat.queued_strike.result != e.personal_result ||
                !EligibleForPersonalCombat(w, *u) || (MagicModifiers(w, u->regiment, u->id).flags & 1))
                continue;
            auto &state = u->personal_combat;
            const auto intent = state.queued_strike;
            state.queued_strike = {};
            state.strike_ready_tick = std::max(state.heavy_recovery_until, w.tick + w.MeleeTicks(PersonalStrikeRecovery(intent.result)));
            u->ready_tick = std::max(u->ready_tick, state.strike_ready_tick);
            if (intent.result == PersonalCombatResult::HeavyStrike)
                state.heavy_recovery_until = state.strike_ready_tick;
            w.last_launch_id = e.id.value;
            w.next_event_id = std::max(w.next_event_id, e.id.value + 1);
            auto &attack = w.attacks.emplace_back(PendingAttack{e.id, e.source, e.target, e.due_tick,
                e.amount, e.hit, u->weapon.range});
            attack.personal_result = intent.result;
            attack.personal_side = intent.side;
            attack.personal_aim_yaw = intent.aim_yaw;
            attack.personal_power = PersonalStrikePower(w, *u, intent.result);
            RecordHeroLaunch(w, attack, *u, false);
            w.events.push_back(e);
            continue;
        }
        const bool field_gun = u && e.projectile && u->platform == BattlePlatform::FieldGun;
        const bool round_shot = field_gun && e.reason == FieldGunRoundShotReason;
        const bool canister = field_gun && e.reason == FieldGunCanisterReason && e.due_tick == w.tick + 1;
        const bool area_fire = !e.target && e.hit && e.aim_point && Finite(*e.aim_point) &&
                               (round_shot || canister);
        const bool structure_fire = u && u->platform == BattlePlatform::Catapult && e.projectile &&
            !e.target && e.aim_point && SiegeSegmentIntact(w, e.siege_segment) &&
            IsSiegeAttacker(w, UnitTeam(w, *u)) && *e.aim_point == SiegeSegmentAimPoint(w, e.siege_segment);
        const bool tower_fire = u && e.projectile && !e.target && !e.siege_segment && e.aim_point &&
            e.siege_tower && e.siege_tower <= w.siege_towers.size() &&
            w.siege_towers[e.siege_tower - 1].remaining_hits &&
            IsFortressBallista(w, *u, FindRegiment(w, u->regiment)) &&
            *e.aim_point == SiegeTowerAimPoint(w.siege_towers[e.siege_tower - 1]);
        if (e.siege_tower && !tower_fire)
            continue;
        if (!u || !u->alive || (!t && !area_fire && !structure_fire && !tower_fire) ||
            (e.projectile && t && !ArtilleryCanTarget(w, *u, *t)))
            continue;
        const auto spell_mods = MagicModifiers(w,u->regiment,u->id);
        if (spell_mods.flags & (e.projectile ? 2 : 1))
            continue;
        if (MagicBlocksShot(w,u->pose.position,
                e.aim_point ? *e.aim_point : t ? t->pose.position : u->pose.position))
            continue;
        if (e.projectile && IsSiegeLizard(w, *u)) {
            if (u->kneeling_fire_tick != w.tick || !u->kneeling_fire_tick) {
                u->kneeling_fire_tick = w.tick + SiegeLizardWindupTicks;
                continue;
            }
            u->kneeling_fire_tick = 0;
        }
        w.last_launch_id = e.id.value;
        w.next_event_id = std::max(w.next_event_id, e.id.value + 1);
        if (e.projectile && u->ammunition && !UsesFortressArrowSupply(w, *u)) {
            if (!u->ammunition_remaining)
                continue;
            --u->ammunition_remaining;
        }
        const bool dagger = u->archer && !e.projectile;
        const auto weapon = e.projectile ? FiringWeapon(*u) : dagger ? DaggerWeapon(*u) : u->weapon;
        auto &cooldown = e.projectile && u->ranged_attack ? u->ranged_ready_tick
                         : dagger ? u->dagger_ready_tick : u->ready_tick;
        const bool scythe = e.reason == ChariotScythe;
        const bool player_dragon_melee = !e.projectile && u->dragon_body_wound_limit &&
            u->control == ControlMode::PlayerControlled;
        const Tick recovery = player_dragon_melee ? std::min<Tick>(weapon.cooldown_ticks, 26) : weapon.cooldown_ticks;
        cooldown = w.tick + (e.projectile ? recovery : w.MeleeTicks(scythe ? 3 : recovery));
        if (e.reason.starts_with(ControlledOffHandStrikeReason) ||
            e.reason.starts_with(ControlledDragonSweepReason))
            cooldown = std::max(cooldown, e.due_tick + 1);
        const bool charge = e.reason.starts_with("cavalry impact");
        const bool pursuit = e.reason.starts_with("pursuit");
        float range = weapon.range;
        if (e.projectile)
            range = e.projectile_range_m > 0.f ? e.projectile_range_m :
                ProjectileRange(w, *u, e.aim_point ? *e.aim_point : t->pose.position);
        auto &attack = w.attacks.emplace_back(PendingAttack{e.id, e.source, e.target, e.due_tick,
            e.amount, e.hit, range, e.projectile, charge, pursuit, {}, {}});
        if (w.scenario.rules.hero_era != HeroEra::None)
            RecordHeroLaunch(w, attack, *u, e.projectile && VolleyRelease(w, FindRegiment(w, u->regiment), *u));
        if (structure_fire || tower_fire) {
            const auto delta = *e.aim_point - u->pose.position;
            u->pose.yaw = std::atan2(delta.y, delta.x);
            attack.siege_segment = e.siege_segment;
            attack.siege_tower = e.siege_tower;
        } else if (t && (DaykanWallPostCanPivot(w, *u, FindRegiment(w, u->regiment)) ||
                        (e.projectile && IsSiegeTowerArcher(w, u->id)))) {
            const auto delta = t->pose.position - u->pose.position;
            u->pose.yaw = std::atan2(delta.y, delta.x);
        } else if (e.projectile && t && (IsFortressBallista(w, *u, FindRegiment(w, u->regiment)) ||
                   (u->platform == BattlePlatform::Catapult && IsSiegeAttacker(w, UnitTeam(w, *u))))) {
            const auto delta = t->pose.position - u->pose.position;
            u->pose.yaw = std::atan2(delta.y, delta.x);
        }
        if (e.hit && round_shot) {
            attack.round_shot = RoundShotTrajectory{u->pose.position, area_fire ? *e.aim_point : t->pose.position};
            attack.damage = weapon.damage;
        }
        if (w.scenario.rules.controlled_arrow_aim && e.projectile && t && t->id == w.controlled &&
            u->platform == BattlePlatform::None &&
            UnitTeam(w, *u) != UnitTeam(w, *t) &&
            (u->ranged_weapon == RangedWeapon::Bow || u->ranged_weapon == RangedWeapon::Crossbow ||
             (u->archer && u->ranged_weapon == RangedWeapon::None)))
            attack.officer_arrow = OfficerArrowTrajectory{u->pose.position, t->pose.position};
        if (canister)
            canister_launches.push_back(e.id);
        if (area_fire && canister)
            area_canister.emplace(e.id, *e.aim_point);
        if (scythe)
            scythe_launches.push_back(e.id);
        if (w.scenario.rules.regiment_tactics && e.projectile && t && UnitTeam(w, *u) != UnitTeam(w, *t))
            if (auto *recipient = FindRegiment(w, t->regiment))
                recipient->last_hostile_shot_tick = w.tick + 1;
        if (charge)
            charges.insert(u->regiment);
        if (e.projectile && (UsesGunpowder(u->ranged_weapon) || u->platform == BattlePlatform::FieldGun))
            smoke_sources.push_back(u->id);
        if (!e.projectile && t && !e.reason.starts_with(ControlledOffHandStrikeReason) &&
            MagicWerewolfStrikes(w,*u) == 2) {
            PendingAttack second = attack;
            const auto defense = t->d20 && !RoutForfeitsMeleeDefense(w, *t)
                ? t->d20->defense + MagicDefense(w, t->regiment, t->id) : 0;
            second.hit = !u->d20 || !t->d20 || DeterministicD20(w.seed, w.tick, u->id, 0x574F4C46ull) +
                u->d20->attack_bonus + spell_mods.attack >= defense;
            second_strikes.push_back(second);
        }
        auto &published = w.events.emplace_back(e);
        published.projectile_range_m = 0.f;
        if (e.projectile && t && IsDragonBreath(*u))
            published.amount = std::max(0.f, e.amount - t->armour);
        if (!mantlets.empty() && e.projectile && e.hit && t && u->platform == BattlePlatform::None &&
            (u->ranged_weapon == RangedWeapon::Bow || u->ranged_weapon == RangedWeapon::Crossbow ||
             (u->ranged_weapon == RangedWeapon::None && u->archer)) && UnitTeam(w, *u) != UnitTeam(w, *t)) {
            float travel_fraction = 1.f;
            if (const auto aim = MantletImpact(mantlets, w.scenario.hill, u->pose.position, t->pose.position,
                                               e.high_arc, travel_fraction)) {
                attack.hit = published.hit = false;
                const Tick flight = e.due_tick > w.tick ? e.due_tick - w.tick : 0;
                attack.due_tick = published.due_tick = w.tick + Tick(std::ceil(float(flight) * travel_fraction));
                published.aim_point = aim;
                published.reason = SiegeMantletImpactReason;
            }
        }
        ++w.combat_events;
    }
    for (auto &strike : second_strikes) {
        strike.id = {w.next_event_id++};
        w.attacks.push_back(strike);
        w.events.push_back({strike.id,w.tick,EventKind::AttackLaunched,strike.source,strike.target,
                            FindUnit(w,strike.source)->regiment,strike.damage,"werewolf second strike",strike.due_tick,strike.hit});
        ++w.combat_events;
    }
    for (const auto id : charges) {
        if (auto *regiment = FindRegiment(w, id))
            RegisterCharge(w, *regiment);
    }
    for (const auto id : smoke_sources) {
        const auto &unit = *FindUnit(w, id);
        constexpr float Radius = 2.5f;
        constexpr Tick Duration = 45; // 2.25 seconds at 20 Hz.
        auto overlapping = std::find_if(w.smoke.begin(), w.smoke.end(), [&](const auto &cloud) {
            return Distance(cloud.center, unit.pose.position) < Radius * .5f;
        });
        if (overlapping == w.smoke.end())
            w.smoke.push_back({unit.pose.position, Radius, w.tick + Duration});
        else
            overlapping->expires_tick = w.tick + Duration;
        Emit(w, EventKind::SmokeCreated, id, {}, unit.regiment, Radius, "gunpowder smoke");
    }
    std::sort(w.attacks.begin(), w.attacks.end(), [](auto &a, auto &b) {
        return a.due_tick != b.due_tick ? a.due_tick < b.due_tick : a.id < b.id;
    });
    struct Damage {
        double amount{};
        UnitId source{};
        EventId cause{};
        AttackAspect aspect{AttackAspect::Front};
        bool projectile{};
        UnitId tower_collapse_source{};
        EventId tower_collapse_cause{};
    };
    const bool tactics = w.scenario.rules.regiment_tactics;
    AttackAspects aspects(w);
    std::map<uint64_t, Damage> damage;
    struct ArmorExchange { UnitId armored; EventId cause; };
    std::map<UnitId, ArmorExchange> fire_armor;
    struct HeavyStagger { UnitId target, source; EventId cause; };
    std::vector<HeavyStagger> heavy_staggers;
    std::vector<PendingAttack> personal_hits;
    const auto note_armor = [&](const UnitState &armored, const UnitState &opponent, EventId cause) {
        if (MagicModifiers(w, armored.regiment, armored.id).flags & 256)
            fire_armor.try_emplace(opponent.id, ArmorExchange{armored.id, cause});
    };
    const auto record_damage = [&](const PendingAttack &attack, const UnitState &target, float amount,
                                   std::string reason, AttackAspect aspect, bool projectile) {
        Emit(w, EventKind::Hit, attack.source, target.id, target.regiment, amount,
             std::move(reason), attack.id, aspect, projectile);
        w.events.back().personal_result = attack.personal_result;
        w.events.back().personal_side = attack.personal_side;
        if (attack.personal_result == PersonalCombatResult::HeavyStrike && amount > 0.f)
            heavy_staggers.push_back({target.id, attack.source, attack.id});
        auto &d = damage[target.id.value];
        d.amount += amount;
        if (!d.cause && d.amount >= target.health && amount > 0.f) {
            d.source = attack.source;
            d.cause = attack.id;
            d.aspect = aspect;
            d.projectile = projectile;
        }
    };
    const auto skeleton_guard = [&](const UnitState &officer, UnitId source) -> const UnitState * {
        const auto *regiment = FindRegiment(w, officer.regiment);
        if (!regiment || !regiment->requires_undead_leadership || regiment->panic ||
            std::ranges::find(w.officers, officer.id, &OfficerSpec::unit) == w.officers.end())
            return nullptr;
        constexpr float GuardReach = 2.f;
        constexpr float GuardHeight = .65f;
        const UnitState *nearest = nullptr;
        auto best = std::pair{GuardReach * GuardReach, UnitId{UINT64_MAX}};
        for (const auto id : regiment->units) {
            const auto *unit = FindUnit(w, id);
            if (!unit || unit->id == officer.id || unit->id == source || !unit->alive ||
                !unit->raiseable_skeleton || unit->regiment != regiment->id ||
                unit->control != ControlMode::FormationControlled || unit->jump_started_tick)
                continue;
            const auto offset = unit->pose.position - officer.pose.position;
            const auto rank = std::pair{Dot(Ground(offset), Ground(offset)), id};
            const auto pending_damage = damage.find(id.value);
            if (rank >= best || std::abs(offset.z) > GuardHeight ||
                (pending_damage != damage.end() && pending_damage->second.amount >= unit->health) ||
                std::ranges::find(w.officers, id, &OfficerSpec::unit) != w.officers.end() ||
                IsTimeSuspended(w, regiment->id, id) ||
                !FortressMeleePath(w, unit->pose.position, officer.pose.position) ||
                MagicBlocksShot(w, unit->pose.position, officer.pose.position))
                continue;
            nearest = unit;
            best = rank;
        }
        return nearest;
    };
    const auto record_hit = [&](const PendingAttack &attack, const UnitState &aimed_at, float amount,
                                std::string reason, AttackAspect aspect, bool projectile, bool direct = false) -> UnitId {
        auto defender = MagicModifiers(w, aimed_at.regiment, aimed_at.id);
        const auto *source = FindUnit(w, attack.source);
        const bool ranged = projectile || attack.projectile;
        if ((defender.flags & 8) || (ranged && (defender.flags & 128)))
            return {};
        if (defender.flags & 64) {
            const int second_roll = DeterministicD20(w.seed, w.tick, aimed_at.id, attack.id.value);
            if (source && source->d20 && aimed_at.d20) {
                const auto attacker = MagicModifiers(w, source->regiment, source->id);
                if (second_roll + source->d20->attack_bonus + attacker.attack <
                    aimed_at.d20->defense + MagicDefense(w, aimed_at.regiment, aimed_at.id) +
                    (ranged ? defender.ranged_defense + (IsAirbornePegasus(w, aimed_at) ? 2 : 0) : 0))
                    return {};
            } else if (second_roll > 10)
                return {};
        }
        const auto *guard = direct && amount > 0.f ? skeleton_guard(aimed_at, attack.source) : nullptr;
        const auto &target = guard ? *guard : aimed_at;
        if (guard) {
            defender = MagicModifiers(w, guard->regiment, guard->id);
            if (ranged && source && IsDragonBreath(*source))
                amount = DragonDamage(attack.damage, *guard);
            reason = "skeleton shielded officer";
        }
        if (target.bansrot != BansrotProfile::None && ranged && source &&
            !IsDragonBreath(*source) && source->ranged_weapon != RangedWeapon::Arcane)
            amount = 0.f;
        bool venomous_strike = false;
        if (source && !ranged) {
            const auto attacker = MagicModifiers(w,source->regiment,source->id);
            venomous_strike = (attacker.flags & 4096) &&
                DeterministicD20(w.seed,w.tick,target.id,attack.id.value) >
                std::clamp((target.d20 ? target.d20->magic_resistance : 10) + defender.resistance - 3,0,20);
            if (venomous_strike)
                amount = std::max(amount, target.dragon_body_wound_limit ? .0001f :
                    EffectiveMonsterKind(target) != MonsterKind::None ? MonsterWoundDamage(w, target) : target.health);
            if ((defender.flags & 8192) &&
                DeterministicD20(w.seed,w.tick,source->id,attack.id.value ^ 0x56454E4FULL) >
                    std::clamp((source->d20 ? source->d20->magic_resistance : 10) + attacker.resistance - 1,0,20)) {
                auto &counter = damage[source->id.value];
                if (counter.amount < source->health) {
                    if (source->dragon_body_wound_limit) {
                        if (RecordDragonWound(w, *FindUnit(w, source->id), attack.id).lethal)
                            counter.amount = source->health;
                    } else {
                        counter.amount += EffectiveMonsterKind(*source) != MonsterKind::None
                            ? MonsterWoundDamage(w, *source) : source->health;
                    }
                }
                counter.source = target.id;
                counter.cause = attack.id;
            }
        }
        if (!target.d20 && defender.defense)
            amount *= std::clamp(1.f - float(defender.defense) * .05f,.1f,2.f);
        auto &d = damage[target.id.value];
        if (target.dragon_body_wound_limit && amount > 0.f) {
            if (source && !ranged && !venomous_strike && DragonScalesDeflect(w, target, *source, attack))
                amount *= .5f;
            else if (d.amount < target.health) {
                const auto wound = RecordDragonWound(w, *FindUnit(w, target.id), attack.id);
                AppendDragonWound(reason, wound);
                if (wound.lethal)
                    amount = std::max(amount, target.health);
            }
        }
        record_damage(attack, target, amount, std::move(reason), aspect, projectile);
        return target.id;
    };
    std::vector<Obstacle> artillery_cover;
    std::optional<std::vector<Obstacle>> breath_cover;
    std::optional<LocalMelee> artillery_contact;
    std::optional<TacticalArchery> artillery_aim;
    const auto artillery = [&]() -> TacticalArchery & {
        if (!artillery_aim) {
            artillery_cover = ProjectileCover(w);
            if (!contact)
                artillery_contact.emplace(w, 0.f);
            artillery_aim.emplace(w, contact ? *contact : *artillery_contact, artillery_cover);
        }
        return *artillery_aim;
    };
    const auto spread_breath = [&](const PendingAttack &attack, const UnitState &source, const UnitState &primary,
                                   UnitId direct_victim) {
        constexpr float BreathRadius = 3.4f, FullDamageRadius = 2.25f;
        constexpr size_t MaxAdditionalVictims = 4;
        const auto origin = source.pose.position;
        const auto impact = primary.pose.position;
        const auto team = UnitTeam(w, source);
        if (!breath_cover)
            breath_cover = ProjectileCover(w);
        const auto clear = [&](Vec3 from, Vec3 to) {
            return !EvaluateTerrainShot(from, to, *breath_cover, true).blocked && FortressAllowsShot(w, from, to) &&
                !MagicBlocksShot(w, from, to) &&
                (!w.scenario.hill || HillHasLineOfSight(*w.scenario.hill, from, to));
        };
        std::vector<std::pair<float, const UnitState *>> nearby;
        for (const auto &victim : w.units) {
            const float distance = Distance(impact, victim.pose.position);
            if (distance > BreathRadius || !victim.alive || victim.id == primary.id || victim.id == direct_victim ||
                UnitTeam(w, victim) == team ||
                IsTimeSuspended(w, victim.regiment, victim.id) ||
                ProjectileDistance(origin, victim.pose.position) > attack.range_m ||
                !clear(impact, victim.pose.position) || !clear(origin, victim.pose.position))
                continue;
            nearby.emplace_back(distance, &victim);
        }
        std::ranges::sort(nearby, [](const auto &a, const auto &b) {
            return std::pair{a.first, a.second->id} < std::pair{b.first, b.second->id};
        });
        const int attack_bonus = source.d20 ? source.d20->attack_bonus + MagicModifiers(w, source.regiment, source.id).attack : 0;
        for (const auto &[distance, victim] : std::span{nearby}.first(std::min(nearby.size(), MaxAdditionalVictims))) {
            // The primary attack roll determines whether any breath connects. Troops
            // caught at the side still get their own ranged defence check.
            const int roll = DeterministicD20(w.seed, w.tick, victim->id, attack.id.value ^ 0x425245415448ull);
            const bool guarded = victim->time_skiff && victim->pose.position.z > 0.f
                ? !PassesAirborneSkiffDefence(w, source, *victim, roll)
                : source.d20 && victim->d20 && roll + attack_bonus < DragonBreathDefence(w, *victim);
            if (guarded)
                continue;
            const float fraction = std::max(0.f, distance - FullDamageRadius) / (BreathRadius - FullDamageRadius);
            const float amount = DragonDamage(attack.damage * std::lerp(1.f, .55f, fraction), *victim);
            record_hit(attack, *victim, amount, "dragon breath", aspects.Classify(source, *victim), true);
        }
    };
    std::vector<PendingAttack> pending;
    std::optional<LocalMelee> personal_contact;
    for (const auto &a : w.attacks) {
        if (a.due_tick > w.tick + 1) {
            pending.push_back(a);
            continue;
        }
        auto *t = FindUnit(w, a.target);
        auto *s = FindUnit(w, a.source);
        if (a.siege_tower) {
            if (a.siege_tower > w.siege_towers.size())
                continue;
            const auto &tower = w.siege_towers[a.siege_tower - 1];
            constexpr uint64_t TowerResistanceSalt = 0x544f574552524553ull;
            const uint64_t salt = TowerResistanceSalt ^ a.id.value ^ (uint64_t(a.siege_tower) << 32);
            const bool bounced = a.hit && tower.remaining_hits &&
                DeterministicD20(w.seed, w.tick + 1, a.source, salt) <= 13;
            std::vector<UnitId> casualties;
            if (!a.hit || bounced || !MarkSiegeTowerDamage(w, a.siege_tower, a.source, a.id, casualties)) {
                BattleEvent miss{{w.next_event_id++}, w.tick + 1, EventKind::Miss, a.source, {},
                    s ? s->regiment : RegimentId{}, 0.f,
                    bounced ? "ballista bolt bounced off siege tower" : "ballista bolt missed siege tower"};
                miss.cause = a.id;
                miss.projectile = true;
                miss.siege_tower = a.siege_tower;
                miss.aim_point = SiegeTowerAimPoint(tower);
                w.events.push_back(std::move(miss));
            }
            for (const auto victim : casualties) {
                const auto &unit = *FindUnit(w, victim);
                record_damage(a, unit, unit.health, "siege tower collapsed", AttackAspect::Front, true);
                auto &d = damage[victim.value];
                d.tower_collapse_source = a.source;
                d.tower_collapse_cause = a.id;
            }
            continue;
        }
        if (a.siege_segment) {
            if ((!a.hit || !s || !DamageSiegeSegment(w, a.siege_segment, a.source, 1, a.id))) {
                BattleEvent miss{{w.next_event_id++}, w.tick + 1, EventKind::Miss, a.source, {},
                                 s ? s->regiment : RegimentId{}, 0.f, "catapult stone missed fortress"};
                miss.cause = a.id;
                miss.projectile = true;
                miss.siege_segment = a.siege_segment;
                miss.aim_point = SiegeSegmentAimPoint(w, a.siege_segment);
                w.events.push_back(std::move(miss));
            }
            continue;
        }
        if (a.hit && a.round_shot && s) {
            bool connected = false;
            for (const auto &impact : artillery().RoundShot(*s, a, a.damage)) {
                if (impact.supply) {
                    DestroyArtillerySupply(w, impact.supply, a.id);
                    connected = true;
                    break;
                }
                if (!impact.unit)
                    break;
                connected = true;
                record_hit(a, *impact.unit, impact.damage, std::string(FieldGunRoundShotReason),
                           AttackAspect::Front, true);
            }
            if (!connected)
                Emit(w, EventKind::Miss, a.source, a.target, {}, 0, "round shot did not hit",
                     a.id, AttackAspect::Front, true);
            continue;
        }
        if (const auto area = area_canister.find(a.id); s && area != area_canister.end()) {
            bool connected = false;
            for (const auto &impact : artillery().CanisterSpread(*s, area->second, {}, UnitTeam(w, *s), a.range_m)) {
                if (!impact.unit)
                    break;
                connected = true;
                record_hit(a, *impact.unit, impact.damage, std::string(FieldGunCanisterReason),
                           AttackAspect::Front, true);
            }
            if (!connected)
                Emit(w, EventKind::Miss, a.source, {}, {}, 0, "canister did not hit",
                     a.id, AttackAspect::Front, true);
            continue;
        }
        if (std::binary_search(scythe_launches.begin(), scythe_launches.end(), a.id)) {
            if (s && s->alive && t && t->alive && UnitTeam(w, *s) != UnitTeam(w, *t)) {
                note_armor(*t, *s, a.id);
                note_armor(*s, *t, a.id);
            }
            if (a.hit && t && t->alive && s && s->alive) {
                const auto aspect = aspects.Classify(*s, *t);
                record_hit(a, *t, a.damage, MeleeReason(ChariotScythe, aspect), aspect, false);
            }
            continue;
        }
        bool hit = a.hit && t && t->alive && s && (!a.projectile || ArtilleryCanTarget(w, *s, *t));
        if (hit && a.officer_arrow) {
            const Vec3 aim = a.officer_arrow->aim;
            const Vec3 feet = t->pose.position;
            const Vec3 horizontal = Ground(feet - aim);
            const bool mounted = t->troop == UnitTroop::Mounted;
            const float radius = mounted ? .65f : .4f;
            bool cleared = Dot(horizontal, horizontal) > radius * radius;
            if (!cleared) {
                // The rendered arrow ends 102 cm above the launch-time target footing.
                constexpr float ArrowAimHeightM = 1.02f;
                const auto &hill = w.scenario.hill;
                const float impact_height = aim.z + ArrowAimHeightM + (hill ? HillHeight(*hill, aim) : 0.f);
                const float feet_height = feet.z + (hill ? HillHeight(*hill, feet) : 0.f);
                const float body_height = mounted ? 2.5f : 2.f;
                cleared = impact_height < feet_height || impact_height > feet_height + body_height;
            }
            if (cleared) {
                Emit(w, EventKind::Miss, a.source, a.target, t->regiment, 0,
                     std::string(OfficerArrowDodgeReason), a.id, AttackAspect::Front, true);
                continue;
            }
        }
        const bool personal = IsPersonalStrike(a.personal_result);
        if (personal) {
            if (hit && EligibleForPersonalCombat(w, *s) &&
                !(MagicModifiers(w, s->regiment, s->id).flags & 1)) {
                if (!contact && !personal_contact)
                    personal_contact.emplace(w, 0.f);
                hit = ValidControlledMeleeTarget(w, *s, *t, a.personal_aim_yaw,
                                                contact ? contact : &*personal_contact, a.range_m);
                if (hit) {
                    note_armor(*t, *s, a.id);
                    note_armor(*s, *t, a.id);
                }
            } else {
                hit = false;
            }
        } else if (!a.projectile && s && t && s->alive && t->alive) {
            const float reach = contact ? contact->MeleeReach(*s, *t, a.range_m) : a.range_m;
            const bool exchange = !IsTimeSuspended(w, s->regiment, s->id) &&
                !IsTimeSuspended(w, t->regiment, t->id) && !MeleeAltitudeSeparates(w, *s, *t) &&
                (!ControlledMeleeFigure(w, *s) || InControlledAttackArc(*s, *t, s->pose.yaw)) &&
                MeleeStrikeDistance(w, *s, *t) <= reach + .0001f &&
                !MagicBlocksShot(w, s->pose.position, t->pose.position) &&
                (contact ? contact->CanStrike(*s, *t, a.range_m) :
                           FortressMeleePath(w, s->pose.position, t->pose.position));
            if (exchange && UnitTeam(w, *s) != UnitTeam(w, *t)) {
                note_armor(*t, *s, a.id);
                note_armor(*s, *t, a.id);
            }
            hit &= exchange;
        } else if (!a.projectile)
            hit = false;
        const bool charge = a.charge && s && t && CavalryImpactGrounded(w, *s, *t) &&
            !TerrainForbidsCharge(s->pose.position, t->pose.position, w.scenario.obstacles,
                                  s->platform == BattlePlatform::ScythedChariot);
        if (hit && !a.projectile && !charge && w.tick + 1 < t->parry_until) {
            constexpr float ParryArcCosine = .57357644f; // 55 degrees on each side.
            const Vec3 toward_attacker = Ground(s->pose.position - t->pose.position);
            const float distance = Length(toward_attacker);
            if (distance > .0001f &&
                Dot(Forward(t->parry_yaw), toward_attacker) >= distance * ParryArcCosine) {
                const Tick perfect_until = t->personal_combat.perfect_parry_until;
                const bool perfect = w.tick + 1 < perfect_until;
                if (perfect_until) {
                    t->personal_combat.counter_target = s->id;
                    t->personal_combat.counter_until = w.tick + 1 + PersonalCounterTicks;
                    if (w.scenario.rules.hero_era == HeroEra::Sengoku)
                        t->perfect_reply_until = perfect ? t->personal_combat.counter_until : 0;
                    t->personal_combat.perfect_parry_until = 0;
                }
                t->parry_until = 0;
                t->parry_yaw = 0.f;
                Tick &melee_ready = t->archer ? t->dagger_ready_tick : t->ready_tick;
                melee_ready = std::min(melee_ready, w.tick + 1);
                Emit(w, EventKind::Parried, t->id, s->id, t->regiment, 0,
                     perfect ? "perfect parry" : "melee strike parried", a.id);
                if (perfect_until)
                    w.events.back().personal_result = perfect ? PersonalCombatResult::PerfectParry : PersonalCombatResult::Parry;
                continue;
            }
        }
        const bool canister = std::binary_search(canister_launches.begin(), canister_launches.end(), a.id);
        if (hit && a.projectile && !canister && UsesGunpowder(s->ranged_weapon) &&
            Roll(w.seed, w.tick, s->id, a.id.value ^ 0x2d49u) < .25f) {
            if (const auto *guard = command::BodyguardForProjectile(w, *s, *t)) {
                record_hit(a, *guard, a.damage, "musket ball struck army escort", AttackAspect::Front, true);
                continue;
            }
        }
        if (hit) {
            const bool dragon_breath = a.projectile && IsDragonBreath(*s);
            float amount = dragon_breath ? DragonDamage(a.damage, *t) : a.damage;
            AttackAspect aspect = AttackAspect::Front;
            if (!tactics && !a.projectile)
                if (const auto *r = FindRegiment(w, s->regiment); r && !r->panic && r->hero.push_until > w.tick)
                    amount *= 1.15f;
            std::string reason = "attack resolved";
            if (tactics || (contact && !a.projectile))
                aspect = aspects.Classify(*s, *t);
            if (tactics) {
                if (!a.projectile) {
                    auto weapon = s->archer ? DaggerWeapon(*s) : s->weapon;
                    if (personal)
                        weapon.damage *= a.personal_power;
                    const auto *defending = FindRegiment(w, t->regiment);
                    const bool defended_square = defending && (IsHorseCavalry(*s) || (charge && IsElephant(s->platform))) &&
                        SquareResistsCavalry(*defending, *s, *t);
                    if (defended_square)
                        aspect = AttackAspect::Front;
                    const bool pursuit = a.pursuit && defending && defending->panic;
                    // Pending damage preserves the momentum at launch. Cap it against
                    // current defenses so a spear line or square can still stop the blow.
                    const bool committed_charge = charge && a.id.value <= w.last_launch_id &&
                        (IsHorseCavalry(*s) || IsElephant(s->platform));
                    amount = MeleeDamage(w, *s, *t, weapon, aspect, charge, pursuit, defended_square,
                                         committed_charge ? MaxChargePace : 1.f);
                    if (committed_charge)
                        amount = std::min(amount, a.damage);
                    reason = MeleeReason(charge ? "cavalry impact" :
                                         pursuit ? "pursuit" : "melee hit", aspect);
                    if (charge) {
                        Emit(w, EventKind::CavalryImpact, a.source, a.target, t->regiment, amount,
                             defended_square ? MeleeReason(CavalryImpactAbsorbedBySquare, aspect) : reason,
                             a.id, aspect);
                        if (SteadySpearFront(defending, *s, *t, aspect) && defending->braced) {
                            auto counter = a;
                            counter.source = t->id;
                            record_hit(counter, *s, s->health, "braced spears stopped a charge",
                                       aspects.Classify(*t, *s), false);
                        } else if (contact)
                            contact->QueueCavalryShove(*s, *t, amount, aspect);
                    }
                } else {
                    if (TestudoShields(w, *s, *t)) {
                        amount *= .4f;
                        reason = "testudo shield cover";
                    }
                    if (UnitTeam(w, *s) == UnitTeam(w, *t))
                        reason = "risky volley: friendly fire";
                }
            }
            // Only the intended victim can earn credit, never the secondary spread.
            // Preserve the existing guard and armour rules for each kind of hit.
            const auto direct_victim = canister
                ? record_hit(a, *t, amount, std::string(FieldGunCanisterReason), AttackAspect::Front, true)
                : record_hit(a, *t, amount, std::move(reason), aspect, dragon_breath || (tactics && a.projectile), true);
            if (a.player_launched && direct_victim == a.target && w.events.back().amount > 0.f) {
                personal_hits.push_back(a);
                personal_hits.back().charge = charge;
            }
            if (canister) {
                for (const auto &impact : artillery().CanisterSpread(*s, t->pose.position, t->id, UnitTeam(w, *s), a.range_m))
                    if (impact.unit)
                        record_hit(a, *impact.unit, impact.damage, std::string(FieldGunCanisterReason),
                                   AttackAspect::Front, true);
            } else {
                if (personal && !direct_victim) {
                    Emit(w, EventKind::Miss, a.source, a.target, {}, 0, "personal strike deflected", a.id, aspect);
                    w.events.back().personal_result = a.personal_result;
                    w.events.back().personal_side = a.personal_side;
                }
                if (dragon_breath && UnitTeam(w, *s) != UnitTeam(w, *t))
                    spread_breath(a, *s, *t, direct_victim);
            }
        } else {
            Emit(w, EventKind::Miss, a.source, a.target, {}, 0, "miss or unavailable target",
                 a.id, AttackAspect::Front, tactics && a.projectile);
            w.events.back().personal_result = a.personal_result;
            w.events.back().personal_side = a.personal_side;
        }
    }
    w.attacks = std::move(pending);
    std::set<RegimentId> close_ranks;
    for (auto &[id, d] : damage) {
        auto *u = FindUnit(w, {id});
        if (!u || !u->alive)
            continue;
        u->health = float(std::max(0.0, double(u->health) - d.amount));
        auto *r = FindRegiment(w, u->regiment);
        if (r && d.amount > 0)
            r->last_damage_tick = w.tick + 1;
        if (u->health <= 0) {
            ApplyCombatCasualty(w, u, r, d.source, d.cause, d.aspect, d.projectile);
            if (d.tower_collapse_cause)
                DropSiegeTowerCorpse(w, *u, d.tower_collapse_source, d.tower_collapse_cause);
            if (r && !tactics)
                close_ranks.insert(r->id);
        }
    }
    // Resolve only direct hits after simultaneous casualties, so an officer who fell
    // on this same tick cannot be rescued. Use the actual killing blow's ID.
    for (const auto &hit : personal_hits) {
        const auto &result = damage.find(hit.target.value)->second;
        if (const auto *actor = FindUnit(w, hit.source))
            RecordHeroHit(w, hit, *actor, result.cause == hit.id && result.source == hit.source, hit.charge);
    }
    for (const auto &stagger : heavy_staggers) {
        auto *victim = FindUnit(w, stagger.target);
        StaggerPersonalCombat(w, *victim, stagger.source, w.tick + 1, PersonalHeavyStaggerTicks, stagger.cause);
    }
    if (controlled_at_start && controlled_at_start != w.controlled)
        std::erase_if(w.attacks, [&](const PendingAttack &a) {
            return IsPersonalStrike(a.personal_result) && a.source == controlled_at_start;
        });
    for (const auto &[id, counter] : fire_armor) {
        auto *foe = FindUnit(w, id);
        if (!foe || !foe->alive)
            continue;
        const int resistance = (foe->d20 ? foe->d20->magic_resistance : D20Profile{}.magic_resistance) +
            MagicModifiers(w, foe->regiment, foe->id).resistance;
        if (DeterministicD20(w.seed, w.tick, id, counter.cause.value ^ 0x4649524541524Dull) >
            std::clamp(resistance, 0, 20))
            ApplyMagicWound(w, counter.armored, *foe);
    }
    if (contact)
        contact->ApplyShoves(w);
    for (auto id : close_ranks) {
        auto *r = FindRegiment(w, id);
        if (r->units.empty() || (contact && contact->Engaged(*r)))
            continue;
        CloseCasualtyGaps(w, *r);
    }
    UpdateBattleOutcome(w);
}
void UpdateBattleOutcome(World &w) {
    if (w.outcome != BattleOutcome::Running)
        return;
    std::set<int32_t> initial, alive;
    for (auto &r : w.regiments) {
        initial.insert(r.team);
        if (!r.units.empty())
            alive.insert(r.team);
    }
    if (const auto defenders = LivingCourtyardArmyCommand(w)) {
        initial.insert(*defenders);
        alive.insert(*defenders);
    }
    if (initial.size() >= 2 && alive.size() <= 1) {
        w.outcome = alive.empty() ? BattleOutcome::Draw : BattleOutcome::Victory;
        if (!alive.empty())
            w.winner_team = *alive.begin();
        ExpireTimeReturns(w);
    }
}
void UpdateMorale(World &w) {
    std::vector<RegimentId> captured_standards;
    for (const auto &event : w.events)
        if (event.kind == EventKind::StandardCaptured)
            captured_standards.push_back(event.regiment);
    for (auto &r : w.regiments) {
        if (r.wall_detachment || r.units.empty() || r.requires_undead_leadership || IsBansrotRegiment(w, r))
            continue;
        const auto effects = GetStaffEffects(w, r);
        uint64_t count = r.units.size();
        bool trophy_shock = false;
        uint64_t incident = 0;
        for (const auto owner : captured_standards)
            if (owner == r.id && !DisciplineTest(w, r,
                    std::clamp(.65f + .15f * (r.morale - 1.f) + .15f * effects.leadership, 0.f, .95f) - .10f,
                    StandardCaptureSalt + incident++))
                trophy_shock = true;
        const bool attrition = r.initial_count &&
            double(count) / double(r.initial_count) < effects.panic_fraction &&
            (r.panic_loss_count == 0 || count < r.panic_loss_count);
        if (!r.panic && (trophy_shock || attrition)) {
            r.panic = true;
            command::WakeCommandForPanicChange(w, r.id);
            r.panic_loss_count = count;
            r.calm_counter = 0;
            r.route.clear();
            r.fortress_transit.reset();
            r.decision_tick = 0;
            r.decision_until = 0;
            if (r.order &&
                (r.order->type == OrderType::Attack || r.order->type == OrderType::MeleeAssault ||
                 r.order->type == OrderType::MoveTo))
                r.order->status = OrderStatus::Cancelled;
            Emit(w, EventKind::OrderChanged, {}, {}, r.id, 0,
                 trophy_shock ? StandardCapturePanicReason : "panic: withdraw to rally point");
        }
        if (!r.panic)
            continue;
        bool enemy = false;
        for (auto &u : w.units)
            if (u.alive && UnitTeam(w, u) != r.team &&
                Distance(u.pose.position, r.pose.position) < w.scenario.rules.rally_safe_radius_m) {
                enemy = true;
                break;
            }
        bool calm =
            r.order && r.order->type == OrderType::Rally &&
            r.order->status == OrderStatus::Active && Commander(w, r.id) &&
            Distance(r.pose.position, RegimentRallyPoint(w, r)) <= w.scenario.rules.rally_tolerance_m &&
            !enemy && (r.last_damage_tick == 0 || r.last_damage_tick < w.tick);
        if (calm)
            ++r.calm_counter;
        else
            r.calm_counter = 0;
        if (r.calm_counter >= effects.calm_ticks) {
            RecordHeroRally(w, r);
            r.panic = false;
            command::WakeCommandForPanicChange(w, r.id);
            r.calm_counter = 0;
            r.ai_action = OrderType::Hold;
            r.ai_target = {};
            r.route.clear();
            r.order->status = OrderStatus::Completed;
            Emit(w, EventKind::OrderChanged, {}, {}, r.id, 0, "rallied: hold");
        }
    }
}
} // namespace battle
