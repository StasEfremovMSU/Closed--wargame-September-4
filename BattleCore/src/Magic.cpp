#include "MagicRules.h"
#include "LocalMelee.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/FortressSiege.h"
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

enum class CircleType { None, Human, Grave };

CircleType CircleForSchool(MagicSchool school) {
    switch (school) {
    case MagicSchool::Fire:
    case MagicSchool::Air:
    case MagicSchool::Illusion:
    case MagicSchool::Nature:
    case MagicSchool::Water:
        return CircleType::Human;
    case MagicSchool::Grave:
        return CircleType::Grave;
    default:
        return CircleType::None;
    }
}

CircleType ExplicitCircle(const OfficerSpec *officer, const UnitState *unit) {
    return officer && officer->magic_circle && officer->role == 1 && unit
        ? CircleForSchool(officer->magic_school) : CircleType::None;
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

bool EffectiveRangedAttack(const World &w, const UnitState &unit) {
    return unit.alive && (unit.archer || unit.ranged_attack) && HasProjectileAmmunition(w, unit);
}

bool HasRangedAttack(const World &w, const RegimentState *regiment, const UnitState *hero) {
    if (hero)
        return EffectiveRangedAttack(w, *hero);
    return regiment && std::ranges::any_of(regiment->units, [&](UnitId id) {
        return EffectiveRangedAttack(w, *FindUnit(w, id));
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

std::vector<UnitId> FireTargets(const World &w, const UnitState &caster, const RegimentState &target,
                                const SpellSpec &spec) {
    std::vector<UnitId> front;
    uint32_t first_row = UINT32_MAX;
    if (target.formation.shape == FormationShape::Rectangle) {
        for (const auto id : target.units)
            first_row = std::min(first_row, FindUnit(w, id)->slot_index / target.formation.columns);
    }
    for (const auto id : target.units) {
        const auto *unit = FindUnit(w, id);
        const bool front_rank = target.formation.shape == FormationShape::Rectangle
            ? unit->slot_index / target.formation.columns == first_row
            : IsFormationFrontRank(target, *unit);
        if (unit->alive && !IsTimeSuspended(w, unit->regiment, unit->id) &&
            (target.units.size() == 1 || front_rank) &&
            Distance(caster.pose.position, unit->pose.position) <= spec.range_m &&
            ClearSpellPath(w, caster.pose.position, unit->pose.position))
            front.push_back(id);
    }
    return front;
}

SpellSpec CastingSpec(SpellKind spell, float range_bonus_m) {
    auto spec = *FindSpellSpec(spell);
    spec.range_m = std::max(0.f, spec.range_m + range_bonus_m);
    return spec;
}

bool EligibleTarget(const World &w, const UnitState &caster, const RegimentState &target, SpellKind spell,
                    float range_bonus_m = 0.f, UnitId selected = {}) {
    const auto spec = CastingSpec(spell, range_bonus_m);
    if ((UnitTeam(w, caster) != target.team) != (spec.target == SpellTarget::Enemy))
        return false;
    if (spec.target == SpellTarget::FallenAlly)
        return !target.wall_detachment && RaiseCandidate(w, caster, target.id, w.tick, spec.range_m, selected);
    if (target.units.empty() || IsTimeSuspended(w, target.id) ||
        Distance(caster.pose.position, target.pose.position) > spec.range_m ||
        (IsMaintainedSpell(spell) && HasEffect(w, target.id, spell)))
        return false;
    return !IsFireAttack(spell) || !FireTargets(w, caster, target, spec).empty();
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
                unit->health = std::min(original->health, unit->health + .3f * original->health);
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

bool ApplyResistanceRoll(const World &w, MagicCastState &cast, const UnitState &target) {
    const int resistance = target.d20 ? target.d20->magic_resistance : D20Profile{}.magic_resistance;
    cast.last_roll = DeterministicD20(w.seed, cast.due_tick, target.id,
                                    SpellSalt ^ uint8_t(cast.spell) ^ cast.caster.value);
    cast.last_threshold = std::clamp(resistance + MagicModifiers(w,target.regiment,target.id).resistance -
        FindSpellSpec(cast.spell)->power - cast.power_bonus, 0, 20);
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
    if (IsFireAttack(cast.spell)) {
        const auto candidates = FireTargets(w, caster, target, CastingSpec(cast.spell, cast.range_bonus_m));
        const auto count = std::min(candidates.size(), cast.spell == SpellKind::FireRing ? size_t{3} : size_t{1});
        UnitId checked{};
        for (const auto id : std::span(candidates).first(count)) {
            auto &victim = *FindUnit(w, id);
            MagicCastState check = cast;
            const bool hit = ApplyResistanceRoll(w, check, victim);
            if (!cast.last_succeeded) {
                checked = id;
                cast.last_roll = check.last_roll;
                cast.last_threshold = check.last_threshold;
                cast.last_roll_is_resistance = true;
            }
            if (hit) {
                cast.last_succeeded = true;
                ApplyMagicLethalHit(w, caster.id, victim);
            }
        }
        return checked;
    }
    if (cast.spell == SpellKind::NatureSnare) {
        const auto *defender = MostResistant(w, target);
        if (!defender || !ApplyResistanceRoll(w, cast, *defender))
            return defender ? defender->id : UnitId{};
    }
    cast.last_succeeded = true;
    MaintainEffect(w, cast);
    return {};
}
#include "MagicBookEffects.inl"
#include "MagicAi.inl"
} // namespace

std::vector<UnitId> MagicCircleRoster(const World &w, UnitId member) {
    const auto *unit = FindUnit(w, member);
    const auto type = ExplicitCircle(CasterOfficer(w, member), unit);
    if (type == CircleType::None || DetachedMagicCircleOrigin(w, *unit))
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
    CircleType type = CircleType::None;
    for (const auto &officer : world.scenario.officers) {
        const auto *original = OriginalUnit(world, officer.unit);
        if (!original || original->regiment != from)
            continue;
        const auto school = ExplicitCircle(&officer, FindUnit(world, officer.unit));
        if (school == CircleType::None || (type != CircleType::None && type != school))
            return false;
        type = school;
        ++count;
    }
    return count == 5;
}

static RegimentId DissolvedMagicCircleOrigin(const World &world, const UnitState &unit) {
    if (ExplicitCircle(CasterOfficer(world, unit.id), &unit) == CircleType::None)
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
            mage.soul_lantern_spent_cycle = LanternCycle(world, now);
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
    if (type == CircleType::None || leader->regiment != unit->regiment ||
        type != ExplicitCircle(CasterOfficer(w, caster), unit))
        return false;
    const auto roster = MagicCircleRoster(w, leader->id);
    return std::ranges::find(roster, caster) != roster.end() && !MagicCircleHasCasualties(w, roster);
}

UnitId PreviewFireBoltTarget(const World &w, UnitId caster_id, RegimentId target_id) {
    const auto *caster = FindUnit(w, caster_id);
    const auto *target = FindRegiment(w, target_id);
    const auto &spec = *FindSpellSpec(SpellKind::FireBolt);
    if (!caster || !caster->alive || !target || UnitTeam(w, *caster) == target->team ||
        Distance(caster->pose.position, target->pose.position) > spec.range_m)
        return {};
    const auto front = FireTargets(w, *caster, *target, spec);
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
        for (const auto &book : AllBookSpells())
            if (size_t(book.spell) >= SpellSpecs.size())
                out[book.spec.school].push_back(book.spell);
        return out;
    }();
    const auto it = lists.find(school);
    return it == lists.end() ? std::span<const SpellKind>{} : std::span<const SpellKind>{it->second};
}

bool SpellCanTargetHero(SpellKind spell) {
    const auto *book = FindBookSpell(spell);
    if (!book)
        return false;
    if (HeroTarget(book->spec.target) || book->spec.target == SpellTarget::Self)
        return true;
    switch (spell) {
    case SpellKind::BookFireArmor: case SpellKind::FireEdge: case SpellKind::BookFireLightImmunity:
    case SpellKind::BookAirHaste: case SpellKind::BookAirWindShield: case SpellKind::BookAirLightImmunity:
    case SpellKind::BookIllusionDreadVision: case SpellKind::BookIllusionHypnosis:
    case SpellKind::BookIllusionLightImmunity: case SpellKind::BookIllusionHatred:
    case SpellKind::NatureSnare: case SpellKind::NatureBark: case SpellKind::NatureBear:
    case SpellKind::BookNatureLightImmunity: case SpellKind::BookWaterMirrorArmor:
    case SpellKind::BookWaterLightImmunity: case SpellKind::GraveSurge:
    case SpellKind::BookGravePoisonWeapon: case SpellKind::BookGraveVenomBreath:
    case SpellKind::BookGraveDemonPortal:
    case SpellKind::BookTimeLoop: case SpellKind::BookTimeGhostArrows: case SpellKind::BookTimeSlow:
        return true;
    default:
        return book->action == BookAction::Dispel;
    }
}

bool HasSpellSchool(const World &w, UnitId caster, SpellKind spell) {
    const auto *spec = FindSpellSpec(spell);
    return spec && CasterSchool(w, caster) == spec->school;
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
    preview.mana_cap = spec->school == MagicSchool::Crown ? 0 : StableManaCap + lanterns.capacity;
    preview.lantern_mana = lanterns.mana;
    preview.lantern_mana_cap = lanterns.capacity;
    preview.mana_cost = CastManaCost(w, *caster, *spec);
    preview.range_m = spec->range_m;
    preview.power = spec->power;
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
    if (book && book->action == BookAction::Dispel && book->check == BookCheck::CasterD20)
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
            preview.power += power_mana / preview.minimum_power_mana * (book->action == BookAction::Dispel ? 2 : 1);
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
    const float range_bonus = preview.range_m - FindSpellSpec(command.spell)->range_m;
    if (UsesBookTargeting(command.spell, command.target)) {
        MagicCastState cast{};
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
    const bool authorized = automatic ? CanAutoCast(w, command.unit, command.spell)
                                      : CanDirectSpellCaster(w, command.unit);
    if (!spec || !authorized || !CanTargetSpell(w, command) ||
        w.tick > UINT64_MAX - MagicWindupTicks - MagicRecoveryTicks)
        return Status::InvalidInput;
    auto *caster = FindUnit(w, command.unit);
    const auto preview = PreviewSpellCast(w, command.unit, command.spell, command.spell_boost,
                                          command.spell_extra_mana, command.spell_additional_range_mana);
    const int cost = preview.mana_cost;
    if (SpellAvailableMana(w,command.unit,command.spell) < cost)
        return Status::InvalidInput;
    auto existing = std::ranges::lower_bound(w.magic_casts, command.unit, {}, &MagicCastState::caster);
    const bool new_caster = existing == w.magic_casts.end() || existing->caster != command.unit;
    if (!new_caster && (existing->due_tick || w.tick < existing->ready_tick))
        return Status::Conflict;
    const bool instantaneous = command.spell == SpellKind::BookTimeRift;
    const Tick due = w.tick + (instantaneous ? 1 : MagicWindupTicks);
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
    cast.power_bonus = preview.power - spec->power;
    cast.range_bonus_m = preview.range_m - spec->range_m;
    cast.time_rift = false;
    cast.time_option = command.spell_option;
    cast.time_yaw = command.spell == SpellKind::BookTimeStasis ? command.pose.yaw : 0.f;
    cast.time_length_m = preview.area_length_m;
    cast.time_width_m = preview.area_width_m;
    if (UsesBookTargeting(cast.spell, cast.selected_unit))
        SelectBookTarget(w,*caster,*FindBookSpell(cast.spell),cast);
    else cast.fallen_unit = spec->target == SpellTarget::FallenAlly
        ? RaiseCandidate(w, *caster, command.regiment, w.tick, preview.range_m, command.target)->id : UnitId{};
    ChangeMana(w, *caster, -cost);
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
        if (!caster || !caster->alive || PlayerReservesMage(w, *caster) ||
            (MagicModifiers(w, caster->regiment, caster->id).flags & 4))
            continue;
        const auto cast = std::ranges::lower_bound(w.magic_casts, caster->id, {}, &MagicCastState::caster);
        if (cast == w.magic_casts.end() || cast->caster != caster->id ||
            (!cast->due_tick && cast->ready_tick <= w.tick))
            ready.push_back(caster->id);
    }
    std::ranges::sort(ready);
    for (auto id : ready) {
        const auto *caster = FindUnit(w, id);
        if (const auto best = PickAutomaticSpell(w, *caster))
            StartMagicCast(w, *best, true);
    }
}

bool GraveMagicActionInRange(const World &w, const UnitState &caster) {
    return CasterSchool(w, caster.id) == MagicSchool::Grave && PickAutomaticSpell(w, caster).has_value();
}

void ResolveMagicCasts(World &w) {
    for (auto &cast : w.magic_casts) {
        if (!cast.due_tick)
            continue;
        auto *caster = FindUnit(w, cast.caster);
        auto *target = FindRegiment(w, cast.target);
        const bool is_book = UsesBookTargeting(cast.spell, cast.selected_unit);
        const auto *book = is_book ? FindBookSpell(cast.spell) : nullptr;
        const bool authorized = cast.automatic ? CanAutoCast(w, cast.caster, cast.spell)
                                               : CanDirectSpellCaster(w, cast.caster);
        const bool valid = authorized && HasSpellSchool(w,caster->id,cast.spell) &&
            !(MagicModifiers(w,caster->regiment,caster->id).flags & 4) &&
            (is_book ? SelectBookTarget(w,*caster,*book,cast) :
             target && EligibleTarget(w,*caster,*target,cast.spell,EffectiveCastRangeBonus(cast),cast.fallen_unit));
        if (valid && cast.due_tick > w.tick + 1)
            continue;
        auto *corpse = valid && cast.fallen_unit &&
                      RaiseCandidate(w, *caster, cast.target, w.tick + 1,
                                     CastingSpec(cast.spell, EffectiveCastRangeBonus(cast)).range_m, cast.fallen_unit,
                                     cast.spell == SpellKind::BookGraveRaiseCommander)
            ? FindUnit(w, cast.fallen_unit) : nullptr;
        const bool cancelled = !valid || (cast.spell == SpellKind::GraveRaise && !corpse);
        cast.last_roll = 0;
        cast.last_threshold = 0;
        cast.last_roll_is_resistance = cast.last_succeeded = false;
        const auto affected = cancelled ? UnitId{} : ResolveWithReactions(w,cast,*caster,target,corpse);
        BattleEvent event{{w.next_event_id++}, w.tick + 1, EventKind::SpellResolved,
                         cast.caster, affected, cast.target, float(cast.last_roll),
                         cancelled ? "spell cancelled" : cast.last_succeeded ? "spell succeeded" : "spell failed",
                         cast.due_tick, cast.last_succeeded};
        if (cast.spell == SpellKind::BookGraveWingedDemon && cast.last_succeeded)
            if (const auto *victim = FindUnit(w, affected))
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
        const auto *book = NewBookSpell(effect.spell) ? FindBookSpell(effect.spell) : nullptr;
        if (effect.spell == SpellKind::BookTimeCorridor)
            return false;
        const bool persistent = effect.spell == SpellKind::BookTimeSlow || effect.spell == SpellKind::BookTimeWinds;
        const bool ground = book && (book->spec.target == SpellTarget::Ground || book->spec.target == SpellTarget::Structure ||
                                      book->spec.target == SpellTarget::ArmyAlly);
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
                    if (PassesD20Attack(w,*puppet,victim)) ApplyMagicLethalHit(w,puppet->id,victim);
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

void AddBookTerrainBlocks(const World &w, std::vector<FormationBlock> &blocks) {
    for (const auto &effect : w.magic_effects) {
        const auto *book = FindBookSpell(effect.spell);
        if (!book || !PhysicalTerrain(*book)) continue;
        const auto box = BookTerrain(*book,effect);
        blocks.push_back({{effect.location,0.f},{box.max_y-box.min_y,box.max_x-box.min_x}});
    }
}

bool IsInTimeCorridor(const World &w, RegimentId regiment) {
    return regiment && std::ranges::any_of(w.magic_effects, [&](const MagicEffectState &effect) {
        return effect.spell == SpellKind::BookTimeCorridor && effect.target == regiment;
    });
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
        if (effect.spell != SpellKind::BookFireWall) continue;
        const auto &book = *FindBookSpell(effect.spell);
        const auto box = BookTerrain(book,effect);
        if (BookGroundArea(book,effect.location,previous) ||
            command::HasLineOfSight(previous,unit.pose.position,std::span(&box,1))) continue;
        if (BurnAtFireWall(w, effect, unit))
            break;
    }
}

bool IsTransformedWolf(const World &w, const MagicEffectState &effect, RegimentId regiment, UnitId unit) {
    if (effect.target != regiment || !unit) return false;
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
        if (!UsesBookTargeting(effect.spell, effect.unit))
            continue;
        const auto &book = *FindBookSpell(effect.spell);
        if (book.spec.school == MagicSchool::Time) {
            if (!EffectOn(effect, regiment, unit))
                continue;
            switch (effect.spell) {
            case SpellKind::BookTimeLoop: time_loop |= effect.result; break;
            case SpellKind::BookTimeGhostArrows: total.time_ghost_arrows = true; break;
            case SpellKind::BookTimeSlow: total.mobility_penalty += effect.result; break;
            case SpellKind::BookTimeWinds: time_winds |= effect.result; break;
            default: break;
            }
            continue;
        }
        const auto *owner = book.spec.target == SpellTarget::ArmyAlly ? FindUnit(w,effect.caster) : nullptr;
        const auto *group = owner ? FindRegiment(w,regiment) : nullptr;
        const auto *figure = owner ? FindUnit(w,unit) : nullptr;
        const bool same_army = owner && (group ? group->team == UnitTeam(w,*owner) :
                                        figure && UnitTeam(w,*figure) == UnitTeam(w,*owner));
        if (!same_army && !EffectOn(effect,regiment,unit)) {
            if (book.spec.target != SpellTarget::Ground || effect.unit ||
                (book.id != "wolf_blizzard" && book.id != "wolf_satiety"))
                continue;
            const auto *r = FindRegiment(w,regiment);
            const auto *u = FindUnit(w,unit);
            if ((!u && !r) || !BookGroundArea(book,effect.location,u ? u->pose.position : r->pose.position))
                continue;
        }
        if (effect.spell == SpellKind::BookWolfWerewolf && !IsTransformedWolf(w,effect,regiment,unit))
            continue;
        if (effect.spell == SpellKind::BookTigerFlamingArrows && unit) {
            const auto *recipient = FindUnit(w, unit);
            if (!recipient || !EffectiveRangedAttack(w, *recipient))
                continue;
        }
        auto m = OutcomeModifiers(book,effect.result);
        if (effect.spell == SpellKind::BookAirStrongWind) {
            const auto *enchanted = FindRegiment(w,regiment);
            const auto *mage = FindUnit(w,effect.caster);
            if (enchanted && mage && enchanted->team != UnitTeam(w,*mage))
                m.ranged_accuracy = -m.ranged_accuracy;
        }
        total.attack += m.attack;
        total.power += m.power;
        total.defense += m.defense;
        total.ranged_accuracy += m.ranged_accuracy;
        total.resistance += m.resistance;
        total.movement *= m.movement;
        total.morale += m.morale;
        total.flags |= m.flags;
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
    return MagicModifiers(w,regiment,unit).power + (HasEffect(w, regiment, SpellKind::FireEdge) ? 3 : 0) +
           (HasEffect(w, regiment, SpellKind::GraveSurge) ? 5 : 0) +
           (HasEffect(w, regiment, SpellKind::NatureBear) ? 4 : 0);
}

int MagicDefense(const World &w, RegimentId regiment, UnitId unit) {
    return MagicModifiers(w,regiment,unit).defense + (HasEffect(w, regiment, SpellKind::NatureBark) ? 2 : 0) +
           (HasEffect(w, regiment, SpellKind::NatureBear) ? 2 : 0) -
           (HasEffect(w, regiment, SpellKind::GraveSurge) ? 2 : 0);
}

float MagicMovementMultiplier(const World &w, RegimentId regiment, UnitId unit) {
    const auto modifiers = MagicModifiers(w, regiment, unit);
    const auto *figure = FindUnit(w, unit);
    const auto *group = FindRegiment(w, regiment);
    const float base = figure ? figure->speed : group ? group->speed : 0.f;
    const float mobility = base > 0.f ? std::max(0.f, base - float(modifiers.mobility_penalty)) / base : 1.f;
    return HasEffect(w, regiment, SpellKind::NatureBear) ? 0.f :
           mobility * modifiers.movement * (HasEffect(w, regiment, SpellKind::NatureSnare) ? .5f : 1.f);
}

float MagicMoralePenalty(const World &w, RegimentId regiment) {
    // Three points on the tabletop's ten-point morale scale.
    return (HasEffect(w, regiment, SpellKind::GraveGloom) ? .3f : 0.f) - MagicModifiers(w,regiment).morale;
}
} // namespace battle
