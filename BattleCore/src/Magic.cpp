#include "MagicRules.h"
#include "LocalMelee.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/FortressSiege.h"
#include <limits>
#include "battle/MagicCircle.h"
#include <map>
#include "battle/command/Services.h"

namespace battle {
static RegimentId DissolvedMagicCircleOrigin(const World &, const UnitState &);
namespace {
constexpr std::array SpellSpecs{
    SpellSpec{MagicSchool::Crown, SpellTarget::Ally, 0, 0, MagicCastRangeM, 0}, // Ward
    SpellSpec{MagicSchool::Crown, SpellTarget::Ally, 0, 0, MagicCastRangeM, 0}, // Mend
    SpellSpec{MagicSchool::Grave, SpellTarget::Enemy, 0, 0, MagicCastRangeM, 0}, // Dread
    SpellSpec{MagicSchool::Grave, SpellTarget::Enemy, 0, 0, MagicCastRangeM, 0}, // Wither
    SpellSpec{MagicSchool::Grave, SpellTarget::FallenAlly, 1, 0, 80.f, 0}, // GraveRaise
    SpellSpec{MagicSchool::Grave, SpellTarget::Enemy, 3, 0, 50.f, 0}, // GraveGloom
    SpellSpec{MagicSchool::Grave, SpellTarget::Ally, 3, 0, 50.f, 0}, // GraveSurge
    SpellSpec{MagicSchool::Fire, SpellTarget::Enemy, 1, 0, 40.f, 0}, // FireBolt
    SpellSpec{MagicSchool::Fire, SpellTarget::Enemy, 3, 0, 30.f, 0}, // FireRing
    SpellSpec{MagicSchool::Fire, SpellTarget::Ally, 4, 0, 30.f, 0}, // FireEdge
    SpellSpec{MagicSchool::Nature, SpellTarget::Enemy, 1, 0, 40.f, 1}, // NatureSnare
    SpellSpec{MagicSchool::Nature, SpellTarget::Ally, 3, 1, 30.f, 0}, // NatureBark
    SpellSpec{MagicSchool::Nature, SpellTarget::Ally, 8, 1, 20.f, 0}, // NatureBear
};
static_assert(SpellSpecs.size() == size_t(SpellKind::NatureBear) + 1);
constexpr std::array CrownSpells{SpellKind::Ward, SpellKind::Mend};
constexpr float MendRecoveryFraction = .3f;
constexpr std::array GraveSpells{SpellKind::GraveRaise, SpellKind::GraveGloom, SpellKind::GraveSurge};
constexpr std::array FireSpells{SpellKind::FireBolt, SpellKind::FireRing, SpellKind::FireEdge};
constexpr std::array NatureSpells{SpellKind::NatureSnare, SpellKind::NatureBark, SpellKind::NatureBear};
constexpr uint64_t SpellSalt = 0x5350454c4cull;
constexpr float CircleRangeM = 14.f;
constexpr float SpellRangeScale = 3.f;
constexpr float SpellRangeBoostM = 10.f; // Five tabletop steps at two metres per step.
constexpr float UnlimitedSpellRange = 100000.f;
constexpr float TimeStepM = 2.f;
constexpr float TimeSpellRangeScale = 3.f;
constexpr float TimeRiftRangePenaltyM = 10.f * TimeStepM;
constexpr float TimeStasisLengthM = 6.f * TimeStepM;
constexpr float TimeStasisWidthM = 3.f * TimeStepM;

const OfficerSpec *CasterOfficer(const World &w, UnitId caster) {
    const auto officer = std::ranges::find(w.officers, caster, &OfficerSpec::unit);
    return officer == w.officers.end() ? nullptr : &*officer;
}

MagicSchool CasterSchool(const World &w, UnitId caster) {
    const auto *officer = CasterOfficer(w, caster);
    return officer ? officer->magic_school : MagicSchool::None;
}

SpellCircle CircleForSchool(MagicSchool school) {
    switch (school) {
    case MagicSchool::Fire:
    case MagicSchool::Air:
    case MagicSchool::Illusion:
    case MagicSchool::Nature:
    case MagicSchool::Water:
        return SpellCircle::Power;
    case MagicSchool::Grave:
        return SpellCircle::Death;
    default:
        return SpellCircle::None;
    }
}

SpellCircle ExplicitCircle(const OfficerSpec *officer, const UnitState *unit) {
    return officer && officer->magic_circle && officer->role == 1 && unit
        ? CircleForSchool(officer->magic_school) : SpellCircle::None;
}

bool MageCommandsRegiment(const World &w, OfficerId mage, RegimentId regiment) {
    if (!w.command_state)
        return false;
    const auto &hierarchy = w.command_state->hierarchy;
    const auto leaf = std::ranges::find(hierarchy.nodes, regiment, &command::CommandNode::regiment);
    if (leaf == hierarchy.nodes.end())
        return false;
    const auto *group = command::FindNode(hierarchy, leaf->parent);
    return group && group->level == command::Level::Group && group->commander == mage;
}

bool HasEffect(const World &w, RegimentId target, SpellKind spell) {
    return std::ranges::any_of(w.magic_effects, [&](const MagicEffectState &effect) {
        return effect.target == target && effect.spell == spell && !effect.unit;
    });
}

bool RequiresRangedAmmunition(SpellKind spell) {
    return spell == SpellKind::BookWaterAccuracy || spell == SpellKind::BookTigerFlamingArrows;
}

bool EffectiveRangedAttack(const World &w, const UnitState &unit) {
    return unit.alive && (unit.archer || unit.ranged_attack) && HasProjectileAmmunition(w, unit);
}

bool HasRangedAttack(const World &w, const RegimentState *regiment, const UnitState *hero) {
    if (hero)
        return EffectiveRangedAttack(w, *hero);
    return regiment && std::ranges::any_of(regiment->units, [&](UnitId id) {
        const auto *member = FindUnit(w, id);
        return member && EffectiveRangedAttack(w, *member);
    });
}

Tick EffectDeadline(Tick origin, Tick duration) {
    return std::min(origin, UINT64_MAX - duration) + duration;
}

const UnitState *RaiseCandidate(const World &w, const UnitState &caster, RegimentId target,
                               Tick tick, float range_m, UnitId required = {}, bool commander = false) {
    const UnitState *best = nullptr;
    for (const auto &unit : w.units) {
        if (unit.regiment != target || unit.alive || !unit.fallen_magic_tick ||
            unit.fallen_magic_tick > tick || tick - unit.fallen_magic_tick >= MagicCycleTicks(w) ||
            (required && unit.id != required) ||
            Distance(caster.pose.position, unit.pose.position) > range_m)
            continue;
        const auto officer = std::ranges::find(w.officers, unit.id, &OfficerSpec::unit);
        const bool officer_casualty = officer != w.officers.end() && officer->role == 2;
        if (officer_casualty != commander)
            continue;
        if (!best || unit.fallen_magic_tick > best->fallen_magic_tick)
            best = &unit;
    }
    return best;
}

const UnitSpec *OriginalUnit(const World &w, UnitId id) {
    const auto original = std::ranges::lower_bound(w.scenario.units, id, {}, &UnitSpec::id);
    return original == w.scenario.units.end() || original->id != id ? nullptr : &*original;
}

bool IsFireAttack(SpellKind spell) {
    return spell == SpellKind::FireBolt || spell == SpellKind::FireRing;
}

bool ClearSpellPath(const World &w, Vec3 from, Vec3 to) {
    return command::HasLineOfSight(from, to, w.scenario.obstacles) &&
           (!w.scenario.hill || HillHasLineOfSight(*w.scenario.hill, from, to));
}

std::vector<UnitId> FireTargets(const World &w, Vec3 origin, const RegimentState &target, float range) {
    const auto offset = origin - target.pose.position;
    auto row_axis = Forward(target.pose.yaw);
    const auto across = Right(target.pose.yaw);
    if (std::abs(Dot(offset, across)) > std::abs(Dot(offset, row_axis)))
        row_axis = across;
    if (Dot(offset, row_axis) < 0.f)
        row_axis = row_axis * -1.f;
    float nearest_row = -std::numeric_limits<float>::infinity();
    for (const auto id : target.units) {
        const auto *unit = FindUnit(w, id);
        if (unit && unit->alive)
            nearest_row = std::max(nearest_row, Dot(unit->slot.position - target.pose.position, row_axis));
    }
    std::vector<UnitId> front;
    const auto depth_tolerance = std::max(.01f, target.formation.spacing_m * .45f);
    for (const auto id : target.units) {
        const auto *unit = FindUnit(w, id);
        if (unit && unit->alive && !IsTimeSuspended(w, unit->regiment, unit->id) &&
            nearest_row - Dot(unit->slot.position - target.pose.position, row_axis) <= depth_tolerance &&
            Distance(origin, unit->pose.position) <= range &&
            ClearSpellPath(w, origin, unit->pose.position))
            front.push_back(id);
    }
    return front;
}

float PowerRingRange(SpellKind spell, float single_range) {
    switch (spell) {
    case SpellKind::BookAirTornado: case SpellKind::BookAirHurricane:
    case SpellKind::BookFireSerpent: case SpellKind::NatureBear:
        return 90.f;
    case SpellKind::BookFireWall: case SpellKind::FireRing:
    case SpellKind::BookIllusionHomesickness: case SpellKind::BookIllusionDreadVision:
        return 120.f;
    case SpellKind::BookFireArmor: case SpellKind::FireEdge:
    case SpellKind::BookAirHaste: case SpellKind::BookAirWindShield:
    case SpellKind::BookAirStrongWind: case SpellKind::BookAirWindHowl:
    case SpellKind::BookIllusionBlindness: case SpellKind::BookIllusionPhantom:
    case SpellKind::BookIllusionHeroism: case SpellKind::BookIllusionHatred:
    case SpellKind::NatureBark: case SpellKind::BookNatureTermites: case SpellKind::BookNatureForest:
    case SpellKind::BookWaterMirrorArmor: case SpellKind::BookWaterStupor: case SpellKind::BookWaterAccuracy:
        return 150.f;
    case SpellKind::FireBolt: case SpellKind::NatureSnare: case SpellKind::BookWaterCompulsion:
        return 180.f;
    default:
        return single_range;
    }
}

int PowerRingStrength(SpellKind spell) {
    return spell == SpellKind::BookFireSerpent || spell == SpellKind::BookIllusionHomesickness ? 1 : 0;
}

SpellSpec CastingSpec(SpellKind spell, float range_bonus_m, SpellCircle circle = {}) {
    auto spec = *FindSpellSpec(spell);
    if (circle == SpellCircle::Power) {
        spec.range_m = PowerRingRange(spell, spec.range_m);
        spec.power += PowerRingStrength(spell);
    }
    spec.range_m = std::max(0.f, spec.range_m + range_bonus_m);
    return spec;
}

Vec3 CastOrigin(const MagicCastState &cast, const UnitState &caster, Tick tick = 0) {
    if (WingedDemonInFlight(cast, tick))
        return cast.location;
    return cast.circle == SpellCircle::Power ? cast.circle_origin : caster.pose.position;
}

unsigned FrontHitCount(SpellKind spell, bool power_ring) {
    return spell == SpellKind::FireRing ? (power_ring ? 5u : 3u) : power_ring ? 2u : 1u;
}

bool EligibleTarget(const World &w, const UnitState &caster, const RegimentState &target, SpellKind spell,
                    float range_bonus_m = 0.f, UnitId selected = {}) {
    const auto spec = CastingSpec(spell, range_bonus_m);
    if ((UnitTeam(w, caster) != target.team) != (spec.target == SpellTarget::Enemy))
        return false;
    if (spec.target == SpellTarget::FallenAlly)
        return !target.wall_detachment && RaiseCandidate(w, caster, target.id, w.tick, spec.range_m, selected);
    if (FindBookSpell(spell) && FindSolitaryMonster(w, target) && !SpellCanTargetMonster(spell))
        return false;
    if (target.units.empty() || IsTimeSuspended(w, target.id) ||
        Distance(caster.pose.position, target.pose.position) > spec.range_m ||
        (IsMaintainedSpell(spell) && HasEffect(w, target.id, spell)))
        return false;
    return !IsFireAttack(spell) || !FireTargets(w, caster.pose.position, target, spec.range_m).empty();
}

void ApplyLegacySpell(World &w, RegimentState &target, SpellKind spell) {
    switch (spell) {
    case SpellKind::Ward:
        target.cohesion = std::min(1.f, target.cohesion + .28f);
        target.morale = std::min(1.f, target.morale + .12f);
        break;
    case SpellKind::Mend:
        for (const auto id : target.units) {
            auto *unit = FindUnit(w, id);
            if (const auto *original = OriginalUnit(w, id); original && unit && unit->alive)
                unit->health = std::min(original->health, unit->health + MendRecoveryFraction * original->health);
        }
        break;
    case SpellKind::Dread:
        if (!target.requires_undead_leadership)
            target.morale = std::max(0.f, target.morale - .24f);
        break;
    case SpellKind::Wither:
        target.fatigue = std::min(1.f, target.fatigue + .24f);
        break;
    default:
        break;
    }
}

bool ApplyResistanceRoll(const World &w, MagicCastState &cast, const UnitState &target,
                         unsigned attempt = 0, int power_reduction = 0) {
    const int resistance = target.d20 ? target.d20->magic_resistance : D20Profile{}.magic_resistance;
    cast.last_roll = DeterministicD20(w.seed, cast.due_tick, target.id,
                                    SpellSalt ^ uint8_t(cast.spell) ^ cast.caster.value ^
                                    (uint64_t(attempt) * 0x9e3779b97f4a7c15ull));
    cast.last_threshold = std::clamp(resistance + MagicModifiers(w,target.regiment,target.id).resistance -
        std::max(0, CastingSpec(cast.spell, 0.f, cast.circle).power + cast.power_bonus - power_reduction), 0, 20);
    cast.last_roll_is_resistance = true;
    return cast.last_roll > cast.last_threshold;
}

const UnitState *MostResistant(const World &w, const RegimentState &target) {
    const UnitState *best = nullptr;
    int32_t best_resistance = -1;
    for (const auto id : target.units) {
        const auto *unit = FindUnit(w, id);
        if (!unit || !unit->alive)
            continue;
        const int resistance = unit->d20 ? unit->d20->magic_resistance : D20Profile{}.magic_resistance;
        if (resistance > best_resistance) {
            best = unit;
            best_resistance = resistance;
        }
    }
    return best;
}

void ApplyRaise(World &w, RegimentState &target, UnitState &corpse) {
    const auto *original = OriginalUnit(w, corpse.id);
    const auto ammunition_remaining = corpse.ammunition_remaining;
    // Reinitialize transient state, keeping the same unit identity for commands and replays.
    corpse = {};
    static_cast<UnitSpec &>(corpse) = *original;
    corpse.ready_tick = w.tick + 1;
    corpse.ammunition_remaining = ammunition_remaining;
    std::vector<UnitState *> members;
    members.reserve(target.units.size());
    for (const auto id : target.units)
        members.push_back(FindUnit(w, id));
    std::ranges::sort(members, {}, &UnitState::slot_index);
    for (size_t i = 0; i < members.size(); ++i)
        members[i]->slot_index = uint32_t(i);
    target.slots.resize(members.size());
    target.ranged_gap_since = 0;
    corpse.slot_index = uint32_t(target.slots.size());
    target.units.push_back(corpse.id);
    target.slots.push_back(target.pose);
    if (target.formation.shape == FormationShape::Rectangle) {
        const auto slots = BuildFormationSlots(target.formation, target.pose, uint32_t(target.slots.size()));
        target.slots.back() = slots.back();
    } else {
        const auto forward = Forward(target.pose.yaw);
        auto rear = 0.f;
        for (const auto &slot : target.slots)
            rear = std::min(rear, Dot(slot.position - target.pose.position, forward));
        target.slots.back().position = target.pose.position + forward * (rear - target.formation.spacing_m);
    }
    corpse.pose = corpse.slot = target.slots.back();
}

void MaintainEffect(World &w, const MagicCastState &cast) {
    // A caster has one instance of each spell. Moving it to a new regiment releases the old one.
    std::erase_if(w.magic_effects, [&](const MagicEffectState &effect) {
        return effect.caster == cast.caster && effect.spell == cast.spell;
    });
    const auto key = std::pair{cast.target, cast.spell};
    const auto where = std::ranges::lower_bound(w.magic_effects, key, {}, [](const MagicEffectState &effect) {
        return std::pair{effect.target, effect.spell};
    });
    w.magic_effects.insert(where, {cast.caster, cast.target, cast.spell});
}

UnitId ApplySpell(World &w, MagicCastState &cast, const UnitState &caster, RegimentState &target, UnitState *corpse) {
    if (cast.spell <= SpellKind::Wither) {
        constexpr std::array Thresholds{8, 9, 10, 11};
        cast.last_roll = DeterministicD20(w.seed, cast.due_tick, caster.id, SpellSalt ^ uint8_t(cast.spell));
        cast.last_threshold = Thresholds[uint8_t(cast.spell)];
        cast.last_succeeded = cast.last_roll >= cast.last_threshold;
        if (cast.last_succeeded)
            ApplyLegacySpell(w, target, cast.spell);
        return {};
    }
    if (cast.spell == SpellKind::GraveRaise) {
        cast.last_roll = DeterministicD20(w.seed, cast.due_tick, caster.id, SpellSalt ^ uint8_t(cast.spell));
        cast.last_threshold = 13;
        cast.last_succeeded = cast.last_roll <= cast.last_threshold;
        corpse->fallen_magic_tick = 0;
        if (cast.last_succeeded)
            ApplyRaise(w, target, *corpse);
        return cast.last_succeeded ? corpse->id : UnitId{};
    }
    cast.last_succeeded = true;
    MaintainEffect(w, cast);
    return {};
}
int CastManaCost(const World &w, const UnitState &caster, const SpellSpec &spec) {
    const auto *officer = CasterOfficer(w, caster.id);
    const int base_cost = officer && officer->simplification_medallion && spec.mana_cost > 0
        ? std::max(1, spec.mana_cost - 1) : spec.mana_cost;
    return base_cost * ((MagicModifiers(w, caster.regiment, caster.id).flags & 2048) ? 2 : 1);
}

#include "MagicBookEffects.inl"
#include "MagicAi.inl"
} // namespace

const UnitState *FindSolitaryMonster(const World &w, const RegimentState &regiment) {
    if (regiment.units.size() != 1)
        return nullptr;
    const auto *unit = FindUnit(w, regiment.units.front());
    return unit && EffectiveMonsterKind(*unit) != MonsterKind::None ? unit : nullptr;
}

MagicSchool MagicCircleRegimentSchool(const World &w, const RegimentState &regiment) {
    if (regiment.formation.shape != FormationShape::Circle || regiment.units.empty())
        return MagicSchool::None;
    const auto *lead = FindUnit(w, regiment.units.front());
    const auto *officer = CasterOfficer(w, regiment.units.front());
    return ExplicitCircle(officer, lead) != SpellCircle::None ? officer->magic_school : MagicSchool::None;
}

std::optional<Vec3> DeathRingDestination(const World &w, const RegimentState &regiment) {
    if (!w.scenario.rules.automatic_magic || w.scenario.rules.stationary_death_ring_team == regiment.team ||
        MagicCircleRegimentSchool(w, regiment) != MagicSchool::Grave)
        return {};
    const auto position = regiment.pose.position;
    constexpr float BowSafetyMarginM = 4.f;
    struct StandoffThreat {
        Vec3 point;
        float range;
    };
    std::vector<StandoffThreat> threats;
    const auto footprint = Footprint(regiment);
    const float safety_margin = BowSafetyMarginM + .5f * footprint.width_m;
    for (const auto &unit : w.units) {
        const bool bow = unit.ranged_weapon == RangedWeapon::Bow || unit.ranged_weapon == RangedWeapon::Crossbow ||
            (unit.ranged_weapon == RangedWeapon::None && unit.archer);
        if (!bow || !EffectiveRangedAttack(w, unit) || unit.archer_skill <= 0.f ||
            UnitTeam(w, unit) == regiment.team || IsTimeSuspended(w, unit.regiment, unit.id))
            continue;
        const auto *owner = FindRegiment(w, unit.regiment);
        if (owner && (owner->panic || owner->fire_discipline == FireDiscipline::Cease))
            continue;
        const auto discipline = owner ? owner->fire_discipline : FireDiscipline::AtWill;
        const float range = ProjectileRange(w, unit, position, discipline);
        if (range > 0.f)
            threats.push_back({{unit.pose.position.x, unit.pose.position.y, position.z}, range + safety_margin});
    }

    constexpr float MeleeSafetyMarginM = 18.f;
    for (const auto &enemy : w.regiments) {
        if (enemy.team == regiment.team || enemy.units.empty() || enemy.panic || enemy.wall_detachment)
            continue;
        const Vec3 point{enemy.pose.position.x, enemy.pose.position.y, position.z};
        const auto size = Footprint(enemy);
        const float reach = MeleeSafetyMarginM + .5f * (footprint.width_m + std::hypot(size.depth_m, size.width_m));
        threats.push_back({point, reach});
    }

    const StandoffThreat *closest = nullptr;
    float clearance = 0.f;
    for (const auto &threat : threats) {
        const float gap = Distance(position, threat.point) - threat.range;
        if (gap < clearance) {
            closest = &threat;
            clearance = gap;
        }
    }
    if (closest) {
        // Try the direct retreat first. In overlapping threat ranges, step
        // toward the point with the best clearance from the entire enemy line.
        const auto away = position - closest->point;
        const float yaw = Length(away) > .01f ? std::atan2(away.y, away.x) : regiment.pose.yaw + Pi;
        const float step = 1.f - clearance;
        auto retreat = position;
        for (const float turn : {0.f, .25f, -.25f, .5f, -.5f, .75f, -.75f, 1.f}) {
            const float heading = yaw + turn * Pi;
            const Pose candidate{position + Forward(heading) * step, heading};
            if (const auto &bounds = w.scenario.field_bounds) {
                const auto inset = TerrainFieldInset(*bounds, heading, .5f * footprint.depth_m, .5f * footprint.width_m);
                if (std::abs(candidate.position.x) > inset.x || std::abs(candidate.position.y) > inset.y)
                    continue;
            }
            float margin = std::numeric_limits<float>::max();
            for (const auto &threat : threats)
                margin = std::min(margin, Distance(candidate.position, threat.point) - threat.range);
            if (margin > clearance && CanContinueFormationMarch(w, regiment, candidate)) {
                retreat = candidate.position;
                clearance = margin;
            }
        }
        return retreat;
    }

    for (const auto &cast : w.magic_casts)
        if (cast.due_tick > w.tick && std::ranges::find(regiment.units, cast.caster) != regiment.units.end())
            return position;
    const auto *leader = FindUnit(w, regiment.units.front());
    if (!leader || !DeathRingAtFullMana(w, *leader))
        return position;
    bool can_cast = false;
    for (const auto id : regiment.units) {
        const auto &mage = *FindUnit(w, id);
        if (PlayerReservesMage(w, mage) || (MagicModifiers(w, regiment.id, id).flags & 4))
            continue;
        if (PickAutomaticSpell(w, mage, true))
            return regiment.pose.position;
        can_cast = true;
    }
    if (!can_cast)
        return {};

    std::optional<Vec3> goal;
    float nearest = std::numeric_limits<float>::max();
    const auto consider = [&](Vec3 target, SpellKind spell) {
        target.z = regiment.pose.position.z;
        const auto delta = target - regiment.pose.position;
        const auto gap = Length(delta);
        if (gap <= .01f || gap >= nearest)
            return;
        const auto range = FindSpellSpec(spell)->range_m;
        // Leave room for the mage on the far side of the circle. An obstructed
        // cast at this range does not justify walking into the enemy ranks.
        const auto standoff = range - 6.f;
        if (standoff >= gap)
            return;
        nearest = gap;
        goal = target - delta * (standoff / gap);
    };
    for (const auto &enemy : w.regiments)
        if (enemy.team != regiment.team && !enemy.units.empty())
            consider(enemy.pose.position, SpellKind::BookGraveWeakness);
    for (const auto &enemy : w.units)
        if (!enemy.regiment && enemy.alive && UnitTeam(w, enemy) != regiment.team && IsHero(w, enemy))
            consider(enemy.pose.position, SpellKind::BookGraveWingedDemon);

    if (goal && !threats.empty()) {
        const auto delta = *goal - position;
        const float length = Length(delta);
        if (length <= .01f)
            return position;
        const auto direction = delta * (1.f / length);
        float safe_travel = length;
        for (const auto &threat : threats) {
            // Stop before crossing a bow's effective range even if the
            // spell destination itself would be clear on the far side.
            const auto offset = threat.point - position;
            const float along = Dot(offset, direction);
            const float penetration = threat.range * threat.range - (Dot(offset, offset) - along * along);
            if (along > 0.f && penetration > 0.f)
                safe_travel = std::min(safe_travel, std::max(0.f, along - std::sqrt(penetration) - .25f));
        }
        goal = position + direction * safe_travel;
    }
    return goal.value_or(position);
}

std::vector<UnitId> MagicCircleRoster(const World &w, UnitId member) {
    const auto *unit = FindUnit(w, member);
    const auto type = ExplicitCircle(CasterOfficer(w, member), unit);
    if (type == SpellCircle::None || DetachedMagicCircleOrigin(w, *unit))
        return {};

    std::vector<UnitId> roster;
    const auto team = UnitTeam(w, *unit);
    for (const auto &officer : w.officers) {
        if (!officer.magic_circle)
            continue;
        const auto *ally = FindUnit(w, officer.unit);
        if (ExplicitCircle(&officer, ally) == type && ally->regiment == unit->regiment &&
            UnitTeam(w, *ally) == team && !DetachedMagicCircleOrigin(w, *ally))
            roster.push_back(officer.unit);
    }
    std::ranges::sort(roster);
    return roster;
}

bool MagicCircleHasCasualties(const World &w, std::span<const UnitId> roster) {
    return std::ranges::any_of(roster, [&](UnitId id) {
        const auto *member = FindUnit(w, id);
        return !member || !member->alive;
    });
}

bool IsIntactMagicCircleRegiment(const World &w, const RegimentState &regiment) {
    constexpr size_t circle_size = 5;
    if (regiment.initial_count != circle_size || regiment.units.size() != circle_size)
        return false;
    const auto roster = MagicCircleRoster(w, regiment.units.front());
    return roster.size() == circle_size && !MagicCircleHasCasualties(w, roster) &&
           std::ranges::is_permutation(regiment.units, roster);
}

static bool AuthoredMagicCircle(const World &world, RegimentId from) {
    const auto regiment = std::ranges::find(world.scenario.regiments, from, &RegimentSpec::id);
    if (regiment == world.scenario.regiments.end() || regiment->formation.shape != FormationShape::Circle)
        return false;
    size_t count = 0;
    SpellCircle type = SpellCircle::None;
    for (const auto &officer : world.scenario.officers) {
        const auto *original = OriginalUnit(world, officer.unit);
        if (!original || original->regiment != from)
            continue;
        const auto school = ExplicitCircle(&officer, FindUnit(world, officer.unit));
        if (school == SpellCircle::None || (type != SpellCircle::None && type != school))
            return false;
        type = school;
        ++count;
    }
    return count == 5;
}

static RegimentId DissolvedMagicCircleOrigin(const World &world, const UnitState &unit) {
    if (ExplicitCircle(CasterOfficer(world, unit.id), &unit) == SpellCircle::None)
        return {};
    const auto *original = OriginalUnit(world, unit.id);
    const auto *circle = original ? FindRegiment(world, original->regiment) : nullptr;
    if (!circle || (unit.regiment && unit.regiment != circle->id) || !circle->units.empty() ||
        circle->initial_count != 5 || !AuthoredMagicCircle(world, circle->id))
        return {};
    return circle->id;
}

RegimentId DetachedMagicCircleOrigin(const World &world, const UnitState &unit) {
    return unit.regiment ? RegimentId{} : DissolvedMagicCircleOrigin(world, unit);
}

void DissolveBrokenMagicCircle(World &world, RegimentState &circle, Tick now) {
    if (circle.units.empty() || circle.initial_count != 5 || circle.units.size() >= circle.initial_count ||
        !AuthoredMagicCircle(world, circle.id))
        return;
    for (const auto id : circle.units) {
        auto &mage = *FindUnit(world, id);
        DebitStableMana(world, mage, {}, PersonalStableMana(world, mage, now), now);
        if (CasterSchool(world, id) == MagicSchool::Grave)
            mage.soul_lantern_spent_cycle = ManaCycle(world, now);
        mage.independent_team = circle.team;
        mage.regiment = {};
        mage.slot = mage.pose;
        mage.slot_index = 0;
        mage.contact_travel = {};
        mage.bypassing = false;
    }
    if (circle.following_officer)
        ClearRegimentFollowing(world, circle.following_officer);
    circle.units.clear();
    circle.slots.clear();
    circle.route.clear();
    circle.waypoint = 0;
    circle.march_lane.reset();
    circle.ranged_gap_since = 0;
    if (circle.order && circle.order->status == OrderStatus::Active)
        circle.order->status = OrderStatus::Cancelled;
    if (world.command_state)
        for (auto &node : world.command_state->hierarchy.nodes)
            if (node.regiment == circle.id)
                node.commander = {};
}

void UpdateMagicCircleFacing(World &w) {
    if (std::ranges::none_of(w.officers, &OfficerSpec::magic_circle))
        return;
    for (auto &regiment : w.regiments) {
        DissolveBrokenMagicCircle(w, regiment, w.tick);
        if (!IsIntactMagicCircleRegiment(w, regiment))
            continue;
        // Formations, terrain and contact can move the mages off their assigned slots.
        Vec3 center;
        for (const auto id : regiment.units)
            center = center + FindUnit(w, id)->pose.position;
        center = center * (1.f / float(regiment.units.size()));
        for (const auto id : regiment.units) {
            auto &pose = FindUnit(w, id)->pose;
            const auto inward = center - pose.position;
            if (inward.x != 0.f || inward.y != 0.f)
                pose.yaw = std::atan2(inward.y, inward.x);
        }
    }
}

bool CanDirectSpellCaster(const World &w, UnitId caster) {
    const auto *leader = FindUnit(w, w.controlled);
    const auto *unit = FindUnit(w, caster);
    if (!leader || !leader->alive || leader->control != ControlMode::PlayerControlled || !unit || !unit->alive)
        return false;
    if (leader == unit)
        return true;
    if (UnitTeam(w, *leader) != UnitTeam(w, *unit) ||
        Distance(leader->pose.position, unit->pose.position) > CircleRangeM)
        return false;

    const auto type = ExplicitCircle(CasterOfficer(w, leader->id), leader);
    if (type == SpellCircle::None || leader->regiment != unit->regiment ||
        type != ExplicitCircle(CasterOfficer(w, caster), unit))
        return false;
    const auto roster = MagicCircleRoster(w, leader->id);
    return std::ranges::find(roster, caster) != roster.end() && !MagicCircleHasCasualties(w, roster);
}

UnitId PreviewFireBoltTarget(const World &w, UnitId caster_id, RegimentId target_id) {
    const auto *caster = FindUnit(w, caster_id);
    const auto *target = FindRegiment(w, target_id);
    if (!caster || !caster->alive || !target || UnitTeam(w, *caster) == target->team)
        return {};
    MagicCastState cast{};
    SetCastCircle(w, *caster, cast);
    const auto origin = CastOrigin(cast, *caster);
    const auto range = CastingSpec(SpellKind::FireBolt, 0.f, cast.circle).range_m;
    const auto front = FireTargets(w, origin, *target, range);
    return front.empty() ? UnitId{} : front.front();
}

const SpellSpec *FindSpellSpec(SpellKind spell) {
    static const auto spells = [] {
        std::array<SpellSpec, size_t(SpellKind::Count)> table{};
        std::ranges::copy(SpellSpecs, table.begin());
        for (const auto &book : AllBookSpells())
            if (size_t(book.spell) >= SpellSpecs.size())
                table[size_t(book.spell)] = book.spec;
        for (size_t i = size_t(SpellKind::Wither) + 1; i < table.size(); ++i)
            if (i != size_t(SpellKind::BookAirTeleport) && table[i].range_m < UnlimitedSpellRange)
                table[i].range_m *= table[i].school == MagicSchool::Time
                    ? TimeStepM * TimeSpellRangeScale : SpellRangeScale;
        return table;
    }();
    return size_t(spell) < spells.size() && spells[size_t(spell)].school != MagicSchool::None
        ? &spells[size_t(spell)] : nullptr;
}

std::span<const SpellKind> SpellsForSchool(MagicSchool school) {
    static const auto lists = [] {
        std::map<MagicSchool,std::vector<SpellKind>> out;
        const auto append = [&](MagicSchool group, const auto &spells) {
            out[group].assign(spells.begin(),spells.end());
        };
        append(MagicSchool::Crown,CrownSpells);
        append(MagicSchool::Grave,GraveSpells);
        append(MagicSchool::Fire,FireSpells);
        append(MagicSchool::Nature,NatureSpells);
        for (const auto &book : AllBookSpells()) {
            if (size_t(book.spell) >= SpellSpecs.size())
                out[book.spec.school].push_back(book.spell);
            if (CircleForSchool(book.spec.school) == SpellCircle::Power &&
                book.spec.mana_cost <= 3 && !book.circle_only)
                out[MagicSchool::Absolute].push_back(book.spell);
        }
        return out;
    }();
    const auto it = lists.find(school);
    return it == lists.end() ? std::span<const SpellKind>{} : std::span<const SpellKind>{it->second};
}

bool SpellTargetsIndividual(SpellKind spell) {
    return spell == SpellKind::BookFirePillar || spell == SpellKind::BookFireSerpent ||
           spell == SpellKind::BookThunderLightning || spell == SpellKind::BookGraveWingedDemon;
}

bool SpellCanTargetHero(SpellKind spell) {
    const auto *book = FindBookSpell(spell);
    if (!book)
        return false;
    if (HeroTarget(book->spec.target) || book->spec.target == SpellTarget::Self || SpellTargetsIndividual(spell))
        return true;
    switch (spell) {
    case SpellKind::FireBolt: case SpellKind::FireRing:
    case SpellKind::BookFireArmor: case SpellKind::FireEdge: case SpellKind::BookFireLightImmunity:
    case SpellKind::BookAirHaste: case SpellKind::BookAirWindShield: case SpellKind::BookAirLightImmunity:
    case SpellKind::BookIllusionDreadVision: case SpellKind::BookIllusionHypnosis:
    case SpellKind::BookIllusionBlindness: case SpellKind::BookIllusionPhantom:
    case SpellKind::BookIllusionLightImmunity: case SpellKind::BookIllusionHatred:
    case SpellKind::NatureSnare: case SpellKind::NatureBark: case SpellKind::NatureBear:
    case SpellKind::BookNatureLightImmunity: case SpellKind::BookWaterMirrorArmor:
    case SpellKind::BookWaterLightImmunity: case SpellKind::BookWaterStupor:
    case SpellKind::BookWaterAccuracy: case SpellKind::BookAirStrongWind: case SpellKind::BookAirHurricane:
    case SpellKind::GraveSurge:
    case SpellKind::BookGravePoisonWeapon: case SpellKind::BookGraveVenomBreath:
    case SpellKind::BookGraveDemonPortal:
    case SpellKind::BookTimeLoop: case SpellKind::BookTimeGhostArrows: case SpellKind::BookTimeSlow:
        return true;
    default:
        return book->action == BookAction::Dispel;
    }
}

bool SpellCanTargetMonster(SpellKind spell) {
    const auto *book = FindBookSpell(spell);
    if (!book || SpellExcludesMonsters(spell))
        return false;
    switch (spell) {
    case SpellKind::BookGraveTemptation: case SpellKind::BookGraveCurse:
    case SpellKind::BookGraveWeakness: case SpellKind::BookGraveGhostArmor:
    case SpellKind::BookGraveSubstitution:
    case SpellKind::BookTimeWinds: case SpellKind::BookTimeReturn:
    case SpellKind::BookWolfWildChase: case SpellKind::BookTigerFlamingArrows: case SpellKind::BookTigerCatEyes:
    case SpellKind::BookAurochsMight: case SpellKind::BookAurochsRegeneration: case SpellKind::BookAurochsGraniteArmor:
        return true;
    default:
        return !HeroTarget(book->spec.target) && (SpellCanTargetHero(spell) || book->action == BookAction::SingleHit);
    }
}

bool HasSpellSchool(const World &w, UnitId caster, SpellKind spell) {
    const auto *spec = FindSpellSpec(spell);
    const auto school = CasterSchool(w, caster);
    if (school != MagicSchool::Absolute)
        return spec && school == spec->school;
    const auto learned = SpellsForSchool(school);
    return std::ranges::find(learned, spell) != learned.end();
}

bool IsShamanSchool(MagicSchool school) {
    return school == MagicSchool::Wolf || school == MagicSchool::Tiger || school == MagicSchool::Aurochs;
}

Tick MagicCycleTicks(const World &w) {
    return Tick(w.scenario.rules.magic_cycle_seconds) * 20;
}

int32_t AvailableMana(const World &w, UnitId caster) {
    const auto *unit = FindUnit(w, caster);
    if (!unit || !unit->alive || IsTimeSuspended(w, unit->regiment, unit->id))
        return 0;
    return AvailableManaAt(w, *unit, CircleMembers(w, *unit), w.tick);
}

int32_t SpellAvailableMana(const World &w, UnitId caster_id, SpellKind spell) {
    const auto *book = FindBookSpell(spell);
    const auto *caster = FindUnit(w,caster_id);
    if (!caster || !caster->alive || !HasSpellSchool(w,caster_id,spell)) return 0;
    return book && book->circle_only && !HasCircle(w, *caster) ? 0 : AvailableMana(w, caster_id);
}

SpellCastPreview PreviewSpellCast(const World &w, UnitId caster_id, SpellKind spell, SpellBoost boost,
                                 int extra_mana, int additional_range_mana) {
    SpellCastPreview preview{};
    const auto *caster = FindUnit(w, caster_id);
    const auto *spec = FindSpellSpec(spell);
    if (!caster || !caster->alive || !spec || !HasSpellSchool(w, caster_id, spell))
        return preview;
    const auto *book = FindBookSpell(spell);
    const auto members = CircleMembers(w, *caster);
    const bool circle = !members.empty();
    const auto lanterns = LanternReserve(w, *caster, members, w.tick);
    preview.mana = int32_t(std::min<int64_t>(StableManaCap, StablePoolMana(w, *caster, members, w.tick))) + lanterns.mana;
    preview.mana_cap = spec->school == MagicSchool::Crown ? 0 :
        IsShamanSchool(spec->school) ? ShamanManaPerCycle : StableManaCap + lanterns.capacity;
    preview.lantern_mana = lanterns.mana;
    preview.lantern_mana_cap = lanterns.capacity;
    preview.mana_cost = CastManaCost(w, *caster, *spec);
    preview.power_ring = circle && ExplicitCircle(CasterOfficer(w, caster_id), caster) == SpellCircle::Power;
    const auto mode_spec = CastingSpec(spell, 0.f, preview.power_ring ? SpellCircle::Power : SpellCircle::None);
    preview.range_m = mode_spec.range_m;
    preview.power = mode_spec.power;
    const auto cast = std::ranges::lower_bound(w.magic_casts, caster_id, {}, &MagicCastState::caster);
    if (cast != w.magic_casts.end() && cast->caster == caster_id)
        preview.ready_tick = cast->ready_tick;
    if (IsTimeSuspended(w, caster->regiment, caster->id))
        preview.mana = preview.lantern_mana = 0;
    if (spec->school == MagicSchool::Time) {
        const auto *officer = CasterOfficer(w, caster_id);
        preview.mana_cap = officer->time_mana_crystals;
        const auto ring = officer->time_ring;
        const bool stasis = spell == SpellKind::BookTimeStasis;
        if (stasis) {
            preview.area_length_m = TimeStasisLengthM;
            preview.area_width_m = TimeStasisWidthM;
        }
        if (ring == TimeRing::Power && book->check == BookCheck::Resistance)
            preview.minimum_power_mana = 2;
        if (ring == TimeRing::Range && spec->range_m < UnlimitedSpellRange)
            preview.minimum_range_mana = 1;
        if (ring == TimeRing::Area && stasis)
            preview.minimum_area_mana = 1;
        const auto valid_amount = [extra_mana](int step) {
            return step && extra_mana >= step && extra_mana <= StableManaCap && extra_mana % step == 0;
        };
        switch (boost) {
        case SpellBoost::None: preview.boost_valid = !extra_mana; break;
        case SpellBoost::Power: preview.boost_valid = valid_amount(preview.minimum_power_mana); break;
        case SpellBoost::Range: preview.boost_valid = valid_amount(preview.minimum_range_mana); break;
        case SpellBoost::AreaLength: case SpellBoost::AreaWidth:
            preview.boost_valid = valid_amount(preview.minimum_area_mana); break;
        }
        preview.boost_valid = preview.boost_valid && additional_range_mana == 0;
        if (preview.boost_valid) {
            preview.mana_cost += extra_mana;
            if (boost == SpellBoost::Power)
                preview.power += extra_mana / 2;
            if (boost == SpellBoost::Range)
                preview.range_m += SpellRangeBoostM * TimeSpellRangeScale * float(extra_mana);
            if (boost == SpellBoost::AreaLength)
                preview.area_length_m += 3.f * TimeStepM * float(extra_mana);
            if (boost == SpellBoost::AreaWidth)
                preview.area_width_m += TimeStepM * float(extra_mana);
        }
        return preview;
    }
    if (book && (circle || spec->school == MagicSchool::Grave)) {
        const bool grave = spec->school == MagicSchool::Grave;
        if (book->check == BookCheck::Resistance || spell == SpellKind::BookFireWall)
            preview.minimum_power_mana = grave ? 2 : 3;
        if (spec->range_m < UnlimitedSpellRange && spec->target != SpellTarget::Self)
            preview.minimum_range_mana = grave ? 1 : 2;
    }
    const bool boost_threshold = book && book->check == BookCheck::CasterD20 &&
        (book->action == BookAction::Dispel || spell == SpellKind::BookWaterDeflect ||
         spell == SpellKind::BookWaterRedirect);
    if (boost_threshold)
        preview.minimum_power_mana = 1;
    const int power_mana = boost == SpellBoost::Power ? extra_mana : 0;
    const int range_mana = boost == SpellBoost::Range ? extra_mana : additional_range_mana;
    const auto valid_amount = [](int mana, int step) {
        return mana == 0 || (step && mana >= step && mana <= StableManaCap && mana % step == 0);
    };
    preview.boost_valid = (!book || !book->circle_only || circle) &&
        (boost == SpellBoost::None ? extra_mana == 0 : boost == SpellBoost::Power ||
         (boost == SpellBoost::Range && additional_range_mana == 0)) &&
        valid_amount(power_mana, preview.minimum_power_mana) &&
        valid_amount(range_mana, preview.minimum_range_mana) && power_mana + range_mana <= StableManaCap;
    if (preview.boost_valid) {
        preview.mana_cost += power_mana + range_mana;
        if (power_mana)
            preview.power += power_mana / preview.minimum_power_mana * (boost_threshold ? 2 : 1);
        if (range_mana)
            preview.range_m += SpellRangeBoostM * float(range_mana / preview.minimum_range_mana);
    }
    return preview;
}

bool CanTargetSpell(const World &w, const Command &command) {
    const auto *caster = FindUnit(w,command.unit);
    if (!caster || !caster->alive || !HasSpellSchool(w,caster->id,command.spell) ||
        (MagicModifiers(w,caster->regiment,caster->id).flags & 4))
        return false;
    const auto preview = PreviewSpellCast(w, command.unit, command.spell, command.spell_boost,
                                          command.spell_extra_mana, command.spell_additional_range_mana);
    if (!preview.boost_valid)
        return false;
    if (!ValidTimeOption(command.spell, command.spell_option))
        return false;
    MagicCastState cast{};
    SetCastCircle(w, *caster, cast);
    const float range_bonus = preview.range_m - CastingSpec(command.spell, 0.f, cast.circle).range_m;
    if (UsesBookTargeting(command.spell, command.target, cast.circle)) {
        cast.spell = command.spell;
        cast.target = command.regiment;
        cast.selected_unit = command.target;
        cast.location = command.pose.position;
        cast.siege_segment = command.siege_segment;
        cast.range_bonus_m = range_bonus;
        if (command.spell == SpellKind::BookTimeStasis) {
            cast.time_yaw = command.pose.yaw;
            cast.time_length_m = preview.area_length_m;
            cast.time_width_m = preview.area_width_m;
        }
        cast.time_option = command.spell_option;
        return SelectBookTarget(w,*caster,*FindBookSpell(command.spell),cast);
    }
    const auto *target = FindRegiment(w, command.regiment);
    return target && EligibleTarget(w,*caster,*target,command.spell,range_bonus,command.target);
}

bool CanTargetSpell(const World &w, UnitId caster, RegimentId target, SpellKind spell) {
    Command command{};
    command.unit = caster;
    command.regiment = target;
    command.spell = spell;
    if (const auto *r = FindRegiment(w,target)) command.pose.position = r->pose.position;
    return CanTargetSpell(w,command);
}

static Status StartMagicCast(World &w, const Command &command, bool automatic) {
    const auto *spec = FindSpellSpec(command.spell);
    const auto *candidate = FindUnit(w, command.unit);
    const bool authorized = automatic ? candidate && !ManualPowerRing(w, *candidate) &&
                                               CanAutoCast(w, command.unit, command.spell)
                                      : CanDirectSpellCaster(w, command.unit);
    if (!spec || !authorized || !CanTargetSpell(w, command) ||
        w.tick > UINT64_MAX - MagicWindupTicks - MagicRecoveryTicks)
        return Status::InvalidInput;
    auto *caster = FindUnit(w, command.unit);
    const auto preview = PreviewSpellCast(w, command.unit, command.spell, command.spell_boost,
                                          command.spell_extra_mana, command.spell_additional_range_mana);
    const int cost = preview.mana_cost;
    const bool automatic_shaman = automatic && IsShamanSchool(CasterSchool(w, caster->id));
    // Automatic decisions happen after this tick's actions. Charge a shaman
    // against the same cycle in which the pending cast first becomes visible.
    const Tick start = w.tick + automatic_shaman;
    const auto mana = automatic_shaman ? PersonalStableMana(w, *caster, start) :
        SpellAvailableMana(w, command.unit, command.spell);
    if (mana < cost || start > UINT64_MAX - MagicWindupTicks - MagicRecoveryTicks)
        return Status::InvalidInput;
    auto existing = std::ranges::lower_bound(w.magic_casts, command.unit, {}, &MagicCastState::caster);
    const bool new_caster = existing == w.magic_casts.end() || existing->caster != command.unit;
    if (!new_caster && (existing->due_tick || w.tick < existing->ready_tick))
        return Status::Conflict;
    const bool instantaneous = command.spell == SpellKind::BookTimeRift;
    const Tick due = start + (instantaneous ? 1 : MagicWindupTicks);
    MagicCastState cast = new_caster ? MagicCastState{} : *existing;
    cast.caster = command.unit;
    cast.target = command.regiment;
    cast.spell = command.spell;
    cast.due_tick = due;
    cast.ready_tick = due + MagicRecoveryTicks;
    cast.selected_unit = command.target;
    cast.location = command.pose.position;
    cast.siege_segment = command.siege_segment;
    cast.last_die = 20;
    cast.fallen_unit = {};
    cast.automatic = automatic;
    SetCastCircle(w, *caster, cast);
    const auto mode_spec = CastingSpec(cast.spell, 0.f, cast.circle);
    cast.power_bonus = preview.power - mode_spec.power;
    cast.range_bonus_m = preview.range_m - mode_spec.range_m;
    cast.time_rift = false;
    cast.time_option = command.spell_option;
    cast.time_yaw = command.spell == SpellKind::BookTimeStasis ? command.pose.yaw : 0.f;
    cast.time_length_m = preview.area_length_m;
    cast.time_width_m = preview.area_width_m;
    if (UsesBookTargeting(cast.spell, cast.selected_unit, cast.circle))
        SelectBookTarget(w,*caster,*FindBookSpell(cast.spell),cast);
    else cast.fallen_unit = spec->target == SpellTarget::FallenAlly
        ? RaiseCandidate(w, *caster, command.regiment, w.tick, preview.range_m, command.target)->id : UnitId{};
    ChangeMana(w, *caster, -cost, start);
    if (instantaneous) {
        FindPendingTimeRift(w, cast.selected_unit)->time_rift = true;
        cast.last_succeeded = true;
        cast.last_roll = cast.last_threshold = 0;
        cast.last_roll_is_resistance = false;
        cast.due_tick = 0;
        cast.automatic = false;
        w.events.push_back({{w.next_event_id++}, due, EventKind::SpellResolved,
                            caster->id, cast.selected_unit, cast.target, 0.f,
                            "spell succeeded", due, true});
    }
    if (new_caster)
        w.magic_casts.insert(existing, cast);
    else
        *existing = cast;
    return Status::Ok;
}

Status StartMagicCast(World &w, const Command &command) {
    return StartMagicCast(w, command, false);
}

void UpdateAutomaticMagic(World &w, std::span<const UnitId> requested) {
    if (!w.scenario.rules.automatic_magic || w.outcome != BattleOutcome::Running)
        return;
    std::vector<UnitId> ready;
    for (const auto &officer : w.officers) {
        // Stagger decisions over one second while keeping the cadence replayable.
        if (officer.magic_school == MagicSchool::None || officer.magic_school == MagicSchool::Time ||
            w.tick % MagicDecisionTicks != officer.unit.value % MagicDecisionTicks ||
            std::ranges::find(requested, officer.unit) != requested.end())
            continue;
        const auto *caster = FindUnit(w, officer.unit);
        if (!caster || !caster->alive || PlayerReservesMage(w, *caster) || ManualPowerRing(w, *caster) ||
            (MagicModifiers(w, caster->regiment, caster->id).flags & 4))
            continue;
        // Leave the remaining personal mana available for explicit orders.
        if (IsShamanSchool(officer.magic_school) &&
            caster->shaman_mana_spent_cycle == ManaCycle(w, w.tick + 1))
            continue;
        const auto cast = std::ranges::lower_bound(w.magic_casts, caster->id, {}, &MagicCastState::caster);
        if (cast == w.magic_casts.end() || cast->caster != caster->id ||
            (!cast->due_tick && cast->ready_tick <= w.tick))
            ready.push_back(caster->id);
    }
    std::ranges::sort(ready);
    for (auto id : ready) {
        const auto *caster = FindUnit(w, id);
        auto best = DeathRingAtFullMana(w, *caster) ? PickAutomaticSpell(w, *caster, true) : std::nullopt;
        if (!best)
            best = PickAutomaticSpell(w, *caster);
        if (best)
            StartMagicCast(w, *best, true);
    }
}

bool GraveMagicActionInRange(const World &w, const UnitState &caster) {
    return CasterSchool(w, caster.id) == MagicSchool::Grave && PickAutomaticSpell(w, caster).has_value();
}

void ResolveMagicCasts(World &w) {
    const Tick resolved_tick = w.tick + 1;
    for (auto &cast : w.magic_casts) {
        if (!cast.due_tick)
            continue;
        const bool demon = cast.spell == SpellKind::BookGraveWingedDemon;
        const bool in_flight = WingedDemonInFlight(cast, w.tick);
        if (in_flight && resolved_tick - cast.due_tick < WingedDemonContactDelayTicks)
            continue;
        auto *caster = FindUnit(w, cast.caster);
        if (in_flight)
            if (const auto *victim = FindUnit(w, cast.selected_unit))
                cast.target = victim->regiment;
        auto *target = FindRegiment(w, cast.target);
        const bool is_book = UsesBookTargeting(cast.spell, cast.selected_unit, cast.circle);
        const auto *book = is_book ? FindBookSpell(cast.spell) : nullptr;
        const bool authorized = in_flight || (cast.automatic ? CanAutoCast(w, cast.caster, cast.spell)
                                                               : CanDirectSpellCaster(w, cast.caster));
        const bool valid = caster && authorized &&
            (in_flight || (HasSpellSchool(w,caster->id,cast.spell) &&
                           !(MagicModifiers(w,caster->regiment,caster->id).flags & 4))) &&
            (is_book ? SelectBookTarget(w,*caster,*book,cast) :
             target && EligibleTarget(w,*caster,*target,cast.spell,EffectiveCastRangeBonus(cast),cast.fallen_unit));
        if (valid && cast.due_tick > resolved_tick)
            continue;
        if (valid && demon && !in_flight) {
            const auto origin = CastOrigin(cast, *caster);
            if (!cast.selected_unit) {
                const auto range = CastingSpec(cast.spell, EffectiveCastRangeBonus(cast), cast.circle).range_m;
                const auto front = FireTargets(w, origin, *target, range);
                cast.selected_unit = front.front(); // SelectBookTarget verified a reachable front.
            }
            // The summoned demon keeps its target and launch origin if the mage releases control.
            cast.location = origin;
            continue;
        }
        auto *corpse = valid && cast.fallen_unit &&
                      RaiseCandidate(w, *caster, cast.target, w.tick + 1,
                                     CastingSpec(cast.spell, EffectiveCastRangeBonus(cast)).range_m, cast.fallen_unit,
                                     cast.spell == SpellKind::BookGraveRaiseCommander)
            ? FindUnit(w, cast.fallen_unit) : nullptr;
        const bool cancelled = (!valid && !in_flight) || (cast.spell == SpellKind::GraveRaise && !corpse);
        cast.last_roll = 0;
        cast.last_threshold = 0;
        cast.last_roll_is_resistance = cast.last_succeeded = false;
        const auto affected = !valid || cancelled ? UnitId{} : ResolveWithReactions(w,cast,*caster,target,corpse);
        if (!cast.last_succeeded && caster && IsShamanSchool(CasterSchool(w, cast.caster))) {
            ExhaustShamanMana(w, *caster, resolved_tick);
            const Tick cycle_ticks = MagicCycleTicks(w);
            cast.ready_tick = resolved_tick + std::min(cycle_ticks - resolved_tick % cycle_ticks,
                                                       UINT64_MAX - resolved_tick);
        }
        BattleEvent event{{w.next_event_id++}, resolved_tick, EventKind::SpellResolved,
                         cast.caster, affected, cast.target, float(cast.last_roll),
                         cancelled ? "spell cancelled" : cast.last_succeeded ? "spell succeeded" : "spell failed",
                         cast.due_tick, cast.last_succeeded};
        if (in_flight)
            if (const auto *victim = FindUnit(w, affected ? affected : cast.selected_unit))
                event.aim_point = victim->pose.position;
        w.events.push_back(event);
        cast.due_tick = 0;
        cast.fallen_unit = {};
        cast.automatic = false;
    }
}

void UpdateMagicEffects(World &w) {
    UpdateTimeCorridors(w);
    const bool upkeep_due = (w.tick + 1) % MagicCycleTicks(w) == 0;
    if (upkeep_due) {
        for (const auto &officer : w.officers) {
            auto *unit = FindUnit(w, officer.unit);
            if (!unit || !unit->alive || officer.magic_school == MagicSchool::None)
                continue;
            const auto circle = CircleMembers(w, *unit);
            if (circle.empty() || circle.front() == unit->id)
                ChangeMana(w, *unit, 0, w.tick + 1);
        }
    }
    std::erase_if(w.magic_effects, [&](const MagicEffectState &effect) {
        auto *caster = FindUnit(w, effect.caster);
        const auto *target = FindRegiment(w, effect.target);
        const auto *unit = FindUnit(w,effect.unit);
        const auto *book = UsesBookTargeting(effect.spell, effect.unit, effect.circle) ? FindBookSpell(effect.spell) : nullptr;
        if (effect.spell == SpellKind::BookTimeCorridor)
            return false;
        const bool persistent = effect.spell == SpellKind::BookTimeSlow || effect.spell == SpellKind::BookTimeWinds;
        const bool ground = book && (book->spec.target == SpellTarget::Ground || book->spec.target == SpellTarget::Structure ||
                                      book->spec.target == SpellTarget::ArmyAlly || AreaBear(effect.spell, effect.circle));
        if (book && book->action == BookAction::DestroyStructure && effect.expires_tick <= w.tick+1) {
            const auto segment = uint32_t(effect.result);
            if (SiegeSegmentIntact(w,segment))
                DamageSiegeSegment(w,segment,effect.caster,w.siege_segments[segment-1].remaining_hits);
            return true;
        }
        if ((!persistent && (!caster || !caster->alive)) ||
            (effect.expires_tick && w.tick + 1 >= effect.expires_tick) ||
            (effect.unit ? !unit || !unit->alive : !ground && (!target || target->units.empty()))) {
            ReleaseBookEffect(w,effect);
            return true;
        }
        if (book && book->circle_only && !HasCircle(w,*caster)) {
            ReleaseBookEffect(w,effect);
            return true;
        }
        if (!upkeep_due || persistent)
            return false;
        if (book && book->action == BookAction::Control && effect.result < 0) {
            const auto *puppet = unit ? unit : target && !target->units.empty() ? FindUnit(w,target->units.front()) : nullptr;
            if (puppet)
                for (auto &victim : w.units) {
                    if (victim.id == puppet->id || !victim.alive || UnitTeam(w,victim) != UnitTeam(w,*puppet) ||
                        Distance(puppet->pose.position,victim.pose.position) > puppet->weapon.range) continue;
                    if (PassesD20Attack(w,*puppet,victim)) ApplyMagicWound(w,puppet->id,victim);
                    break;
                }
        }
        const int upkeep = FindSpellSpec(effect.spell)->upkeep;
        if (effect.next_upkeep_tick > w.tick + 1)
            return false;
        if (upkeep && (IsTimeSuspended(w, caster->regiment, caster->id) ||
                       AvailableManaAt(w, *caster, CircleMembers(w, *caster), w.tick + 1) < upkeep)) {
            ReleaseBookEffect(w,effect);
            return true;
        }
        if (upkeep)
            ChangeMana(w, *caster, -upkeep, w.tick + 1);
        return false;
    });
    if (upkeep_due)
        for (auto &effect : w.magic_effects)
            if (effect.next_upkeep_tick && effect.next_upkeep_tick <= w.tick + 1)
                effect.next_upkeep_tick = EffectDeadline(w.tick + 1, 2 * MagicCycleTicks(w));
}

void RecordMagicCasualty(World &w, UnitId source, UnitState &victim) {
    if (victim.time_returned)
        return;
    if (const auto circle = CircleMembers(w, victim); !circle.empty())
        DebitStableMana(w, victim, circle, StablePoolMana(w, victim, circle, w.tick), w.tick);
    if (victim.raiseable_skeleton)
        victim.fallen_magic_tick = w.tick + 1;
    const auto first_harvest = w.events.size();
    const auto harvest = [&](UnitState &mage, int income) {
        const int before = AvailableMana(w, mage.id);
        ChangeMana(w, mage, income);
        const int gained = AvailableMana(w, mage.id) - before;
        if (gained <= 0)
            return;
        for (size_t i = first_harvest; i < w.events.size(); ++i)
            if (w.events[i].target == mage.id) {
                w.events[i].amount += float(gained);
                return;
            }
        // Presentation events do not consume combat IDs, which also seed attack rolls.
        BattleEvent event{{}, w.tick + 1, EventKind::GraveManaHarvested,
                          victim.id, mage.id, mage.regiment, float(gained)};
        event.aim_point = victim.pose.position;
        w.events.push_back(event);
    };
    if (const auto *killer = FindUnit(w,source); killer && UnitTeam(w,*killer) != UnitTeam(w,victim)) {
        for (const auto &effect : w.magic_effects)
            if (effect.spell == SpellKind::BookGraveMagicNet && EffectOn(effect,killer->regiment,killer->id))
                if (auto *owner = FindUnit(w,effect.caster); owner && owner->alive)
                    harvest(*owner, 1);
    }
    if (!w.scenario.rules.reference_grave_mana)
        return;
    const auto *attacker = FindUnit(w, source);
    const auto *regiment = attacker ? FindRegiment(w, attacker->regiment) : nullptr;
    if (!regiment || regiment->team == UnitTeam(w, victim))
        return;
    const auto officer = std::ranges::find(w.officers, victim.id, &OfficerSpec::unit);
    const int income = officer == w.officers.end() ? 1 : officer->magic_school == MagicSchool::None ? 2 : 3;
    std::vector<UnitId> credited;
    for (const auto &spec : w.officers) {
        if (spec.magic_school != MagicSchool::Grave)
            continue;
        auto *mage = FindUnit(w, spec.unit);
        if (mage && mage->alive &&
            (mage->regiment == regiment->id || regiment->following_officer == mage->id ||
             (!mage->regiment && MageCommandsRegiment(w, spec.id, regiment->id)))) {
            const auto circle = CircleMembers(w, *mage);
            const auto pool = circle.empty() ? mage->id : circle.front();
            if (std::ranges::find(credited, pool) == credited.end()) {
                harvest(*mage, income);
                credited.push_back(pool);
            }
        }
    }
}

bool IsMaintainedSpell(SpellKind spell) {
    if (NewBookSpell(spell)) {
        const auto &book = *FindBookSpell(spell);
        return book.action == BookAction::Status || book.action == BookAction::Barrier || book.action == BookAction::Forest ||
               book.action == BookAction::Control || book.action == BookAction::Reflect || book.action == BookAction::Deflect ||
               book.action == BookAction::DestroyStructure || book.action == BookAction::MoveAway ||
               book.id == "water_redirect" || book.action == BookAction::DepleteAmmo;
    }
    return spell == SpellKind::FireEdge || spell == SpellKind::GraveGloom || spell == SpellKind::GraveSurge ||
           spell == SpellKind::NatureSnare || spell == SpellKind::NatureBark || spell == SpellKind::NatureBear;
}

void AddBookTerrainBlocks(const World &w, std::vector<FormationBlock> &blocks,
                          std::vector<FormationBlock> &fire_walls) {
    for (const auto &effect : w.magic_effects) {
        const auto *book = FindBookSpell(effect.spell);
        if (!book || (!PhysicalTerrain(*book) && effect.spell != SpellKind::BookFireWall))
            continue;
        const auto box = BookTerrain(*book, effect);
        auto &destination = effect.spell == SpellKind::BookFireWall ? fire_walls : blocks;
        destination.push_back({{effect.location, 0.f}, {box.max_y - box.min_y, box.max_x - box.min_x}});
    }
}

float FireWallMovementLimit(const World &w, Pose from, Pose to, FormationFootprint footprint) {
    const float padding = .5f * (footprint.depth_m + footprint.width_m);
    float limit = 1.f;
    for (const auto &effect : w.magic_effects) {
        if (effect.spell != SpellKind::BookFireWall ||
            std::min(from.position.z, to.position.z) >= effect.location.z + FireWallClearanceM)
            continue;
        const auto box = BookTerrain(*FindBookSpell(effect.spell), effect);
        if (std::max(from.position.x, to.position.x) + padding <= box.min_x ||
            std::min(from.position.x, to.position.x) - padding >= box.max_x ||
            std::max(from.position.y, to.position.y) + padding <= box.min_y ||
            std::min(from.position.y, to.position.y) - padding >= box.max_y)
            continue;
        const Pose wall{effect.location, 0.f};
        const FormationFootprint size{box.max_y - box.min_y, box.max_x - box.min_x};
        const bool overlapping = RectanglesOverlap(from, footprint, wall, size);
        // Fire cast on an occupied spot can catch figures inside. Those figures
        // can leave, while figures just touching the wall cannot move into it.
        if (overlapping && InsideFireWallFootprint(box, from.position))
            continue;
        constexpr FormationFootprint CenterSweep{.00001f, .00001f};
        limit = std::min(limit, SweepLimit(from, to, overlapping ? CenterSweep : footprint, wall, size));
    }
    return limit;
}

bool IsInTimeCorridor(const World &w, RegimentId regiment) {
    return regiment && std::ranges::any_of(w.magic_effects, [&](const MagicEffectState &effect) {
        return effect.spell == SpellKind::BookTimeCorridor && effect.target == regiment;
    });
}

bool IsTimeReturnTarget(const World &w, const UnitState &unit) {
    if (unit.alive || unit.time_returned || (EffectiveMonsterKind(unit) == MonsterKind::None && !IsHero(w, unit)))
        return false;
    const auto *regiment = FindRegiment(w, unit.regiment);
    return !regiment || !regiment->wall_detachment;
}

bool IsTimeSuspended(const World &w, RegimentId regiment, UnitId unit) {
    if (w.magic_effects.empty())
        return false;
    if (IsInTimeCorridor(w, regiment))
        return true;
    const auto *figure = FindUnit(w, unit);
    const auto *group = FindRegiment(w, regiment);
    if (!figure && !group)
        return false;
    const auto position = figure ? figure->pose.position : group->pose.position;
    return std::ranges::any_of(w.magic_effects, [&](const MagicEffectState &effect) {
        return effect.spell == SpellKind::BookTimeStasis &&
               InsideStasis(effect.location, effect.time_yaw, effect.time_length_m, effect.time_width_m, position);
    });
}

void ExpireTimeReturns(World &w) {
    if (w.outcome == BattleOutcome::Running)
        return;
    for (auto &unit : w.units)
        if (unit.alive && unit.time_returned)
            ApplyMagicLethalHit(w, {}, unit);
}

bool MagicBlocksShot(const World &w, Vec3 from, Vec3 to) {
    for (const auto &effect : w.magic_effects) {
        if (effect.spell == SpellKind::BookTimeStasis) {
            const auto box = StasisBounds(effect.time_length_m, effect.time_width_m);
            if (!command::HasLineOfSight(StasisLocal(effect.location, effect.time_yaw, from),
                                        StasisLocal(effect.location, effect.time_yaw, to), std::span(&box, 1)))
                return true;
        }
        if (effect.spell != SpellKind::BookFireWall) continue;
        const auto box = BookTerrain(*FindBookSpell(effect.spell),effect);
        if (!command::HasLineOfSight(from,to,std::span(&box,1))) return true;
    }
    return false;
}

void CheckFireWallCrossing(World &w, UnitState &unit, Vec3 previous) {
    if (!unit.alive || previous == unit.pose.position) return;
    for (const auto &effect : w.magic_effects) {
        const auto point = unit.pose.position;
        if (effect.spell != SpellKind::BookFireWall ||
            std::min(previous.z, point.z) >= effect.location.z + FireWallClearanceM)
            continue;
        const auto box = BookTerrain(*FindBookSpell(effect.spell), effect);
        if (InsideFireWallFootprint(box, previous) ||
            command::HasLineOfSight({previous.x, previous.y, 0.f}, {point.x, point.y, 0.f}, std::span(&box, 1)))
            continue;
        if (BurnAtFireWall(w, effect, unit))
            break;
    }
}

void ConstrainFireWallMovement(World &w, UnitState &unit, Vec3 previous) {
    if (!unit.alive || previous == unit.pose.position)
        return;
    const auto *regiment = FindRegiment(w, unit.regiment);
    const float width = regiment ? 2.f * regiment->formation.body_radius_m : .6f;
    const float limit = FireWallMovementLimit(w, {previous, unit.pose.yaw}, unit.pose, {width, width});
    if (limit < 1.f)
        unit.pose.position = previous + (unit.pose.position - previous) * limit;
}

bool IsTransformedWolf(const World &w, const MagicEffectState &effect, RegimentId regiment, UnitId unit) {
    if (effect.target != regiment || !unit) return false;
    const auto *figure = FindUnit(w, unit);
    if (!figure || EffectiveMonsterKind(*figure) != MonsterKind::None)
        return false;
    const auto *r = FindRegiment(w,regiment);
    if (!r) return false;
    const size_t count = effect.result < 0 ? 4 : effect.result > 0 ? 5 : 3;
    auto affected = std::span(r->units).first(std::min(count,r->units.size()));
    return std::ranges::find(affected,unit) != affected.end();
}

int MagicWerewolfStrikes(const World &w, const UnitState &unit) {
    return std::ranges::any_of(w.magic_effects, [&](const MagicEffectState &effect) {
        return effect.spell == SpellKind::BookWolfWerewolf && effect.result >= 0 &&
               IsTransformedWolf(w,effect,unit.regiment,unit.id);
    }) ? 2 : 1;
}

namespace {
std::optional<BookModifiers> BookModifiersForEffect(const World &w, const MagicEffectState &effect,
                                                     RegimentId regiment, UnitId unit) {
    if (!UsesBookTargeting(effect.spell, effect.unit, effect.circle))
        return std::nullopt;
    const auto &book = *FindBookSpell(effect.spell);
    const bool bear_area = AreaBear(effect.spell, effect.circle);
    const auto *owner = book.spec.target == SpellTarget::ArmyAlly ? FindUnit(w,effect.caster) : nullptr;
    const auto *group = owner ? FindRegiment(w,regiment) : nullptr;
    const auto *army_figure = owner ? FindUnit(w,unit) : nullptr;
    const bool same_army = owner && (group ? group->team == UnitTeam(w,*owner) :
                                    army_figure && UnitTeam(w,*army_figure) == UnitTeam(w,*owner));
    if (IsWolfGroundWeather(effect.spell) && !effect.unit) {
        const auto *figure = FindUnit(w, unit);
        const auto *r = FindRegiment(w, figure ? figure->regiment : regiment);
        const auto *monster = r ? FindSolitaryMonster(w, *r) : nullptr;
        if (effect.result < 0 || (!r && !figure) ||
            !BookGroundArea(book, effect.location,
                            monster ? monster->pose.position : r ? r->pose.position : figure->pose.position))
            return std::nullopt;
    } else if (bear_area) {
        const auto *bear = FindUnit(w, effect.caster);
        const auto *r = FindRegiment(w, regiment);
        const auto *u = FindUnit(w, unit);
        // Keep the entire formed regiment under the same modifier.
        if (!bear || (!r && !u) || (r ? r->team : UnitTeam(w, *u)) != UnitTeam(w, *bear) ||
            Distance(effect.location, r ? r->pose.position : u->pose.position) > 30.f)
            return std::nullopt;
    } else if (!same_army && !EffectOn(effect,regiment,unit)) {
        const auto *figure = FindUnit(w, unit);
        const auto *burdened = FindUnit(w, effect.unit);
        bool shared_burden = false;
        if (effect.spell == SpellKind::BookWaterDoubleBurden && effect.circle == SpellCircle::Power && effect.result > 0 &&
            figure && burdened) {
            const auto circle = MagicCircleRoster(w, burdened->id);
            shared_burden = std::ranges::find(circle, figure->id) != circle.end();
        }
        if (!shared_burden)
            return std::nullopt;
    }
    if (effect.spell == SpellKind::BookWolfWerewolf && !IsTransformedWolf(w,effect,regiment,unit))
        return std::nullopt;
    if (unit && RequiresRangedAmmunition(effect.spell)) {
        const auto *figure = FindUnit(w, unit);
        if (!figure || !EffectiveRangedAttack(w, *figure))
            return std::nullopt;
    }
    auto m = OutcomeModifiers(book, effect.result, effect.circle);
    if (effect.spell == SpellKind::BookAirStrongWind) {
        const auto *enchanted = FindRegiment(w,regiment);
        const auto *figure = FindUnit(w, unit);
        const auto *mage = FindUnit(w, effect.caster);
        const int team = enchanted ? enchanted->team : figure ? UnitTeam(w, *figure) : -1;
        if (mage && team != UnitTeam(w, *mage))
            m.ranged_range_steps = effect.circle == SpellCircle::Power ? -6 : -4;
    }
    return m;
}
} // namespace

bool MagicEffectHasModifiers(const World &w, const MagicEffectState &effect, RegimentId regiment, UnitId unit) {
    const auto m = BookModifiersForEffect(w,effect,regiment,unit);
    return m && (m->attack || m->power || m->defense || m->ranged_accuracy || m->resistance ||
                 m->movement != 1.f || m->morale != 0.f || m->flags ||
                 m->ranged_defense || m->ranged_range_steps || m->dread_checks || m->suppress_melee_gain);
}

BookModifiers MagicModifiers(const World &w, RegimentId regiment, UnitId unit) {
    BookModifiers total{};
    if (IsTimeSuspended(w, regiment, unit)) {
        total.movement = 0.f;
        total.flags = 1 | 2 | 4 | 8 | 512;
        return total;
    }
    int time_loop = 0;
    int time_winds = 0;
    for (const auto &effect : w.magic_effects) {
        const auto modifiers = BookModifiersForEffect(w,effect,regiment,unit);
        if (!modifiers)
            continue;
        if (FindSpellSpec(effect.spell)->school == MagicSchool::Time) {
            switch (effect.spell) {
            case SpellKind::BookTimeLoop: time_loop |= effect.result; break;
            case SpellKind::BookTimeGhostArrows: total.time_ghost_arrows = true; break;
            case SpellKind::BookTimeSlow: total.mobility_penalty += effect.result; break;
            case SpellKind::BookTimeWinds: time_winds |= effect.result; break;
            default: break;
            }
            continue;
        }
        const auto &m = *modifiers;
        total.attack += m.attack;
        total.power += m.power;
        total.defense += m.defense;
        total.ranged_accuracy += m.ranged_accuracy;
        total.resistance += m.resistance;
        total.movement *= m.movement;
        total.morale += m.morale;
        total.flags |= m.flags;
        total.ranged_defense += m.ranged_defense;
        total.ranged_range_steps += m.ranged_range_steps;
        total.dread_checks = std::max(total.dread_checks, m.dread_checks);
        total.suppress_melee_gain |= m.suppress_melee_gain;
    }
    if (time_loop & (1 << uint8_t(SpellOption::TimeLoopMove)))
        total.movement *= 2.f;
    if (time_winds & 1) {
        --total.attack;
        --total.power;
        --total.defense;
    }
    if (time_winds & 2) {
        --total.ranged_accuracy;
        total.ranged_range_penalty_m = 3.f * TimeStepM;
    }
    return total;
}

int MagicMeleePower(const World &w, RegimentId regiment, UnitId unit) {
    return MagicModifiers(w,regiment,unit).power + (HasEffect(w, regiment, SpellKind::GraveSurge) ? 5 : 0);
}

int MagicDefense(const World &w, RegimentId regiment, UnitId unit) {
    return MagicModifiers(w,regiment,unit).defense - (HasEffect(w, regiment, SpellKind::GraveSurge) ? 2 : 0);
}

float MagicMovementMultiplier(const World &w, RegimentId regiment, UnitId unit) {
    const auto modifiers = MagicModifiers(w, regiment, unit);
    const auto *figure = FindUnit(w, unit);
    const auto *group = FindRegiment(w, regiment);
    const float base = figure ? figure->speed : group ? group->speed : 0.f;
    const float mobility = base > 0.f ? std::max(0.f, base - float(modifiers.mobility_penalty)) / base : 1.f;
    return mobility * modifiers.movement;
}

float MagicMoralePenalty(const World &w, RegimentId regiment) {
    // Three points on the tabletop's ten-point morale scale.
    return (HasEffect(w, regiment, SpellKind::GraveGloom) ? .3f : 0.f) - MagicModifiers(w,regiment).morale;
}
} // namespace battle
