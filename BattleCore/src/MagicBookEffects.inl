// Included inside Magic.cpp's private namespace so book and legacy casts share combat helpers.
bool NewBookSpell(SpellKind spell) {
    return size_t(spell) >= SpellSpecs.size() && FindBookSpell(spell);
}

bool HeroTarget(SpellTarget kind) {
    return kind == SpellTarget::HeroAlly || kind == SpellTarget::HeroEnemy ||
           kind == SpellTarget::HeroAny;
}

bool IsHero(const World &w, const UnitState &unit) {
    return IsElephant(unit.platform) ||
           std::ranges::find(w.officers, unit.id, &OfficerSpec::unit) != w.officers.end();
}

bool SpellExcludesMonsters(SpellKind spell) {
    switch (spell) {
    case SpellKind::BookAirStrongWind: case SpellKind::BookAirTornado: case SpellKind::BookAirHurricane:
    case SpellKind::BookAirWindHowl: case SpellKind::BookIllusionHeroism: case SpellKind::BookIllusionHomesickness:
    case SpellKind::BookWaterAccuracy: case SpellKind::BookWolfWerewolf: case SpellKind::BookTigerClaw:
    case SpellKind::BookTigerRage:
        return true;
    default:
        return false;
    }
}

bool UsesBookTargeting(SpellKind spell, UnitId selected, SpellCircle circle = {}) {
    return NewBookSpell(spell) || IsFireAttack(spell) || spell == SpellKind::FireEdge ||
           spell == SpellKind::NatureSnare || spell == SpellKind::NatureBark || spell == SpellKind::NatureBear ||
           (circle == SpellCircle::Power && FindBookSpell(spell)) ||
           (selected && SpellCanTargetHero(spell));
}

bool AreaBear(SpellKind spell, SpellCircle circle) {
    return spell == SpellKind::NatureBear && circle == SpellCircle::Power;
}

bool IllusionImmune(const World &w, const BookSpellSpec &book, const UnitState *unit,
                    const RegimentState *regiment) {
    if (book.spec.school != MagicSchool::Illusion || book.action == BookAction::Dispel ||
        book.id == "illusion_light_immunity")
        return false;
    if (regiment && regiment->requires_undead_leadership)
        return true;
    if (unit)
        return unit->raiseable_skeleton;
    if (!regiment)
        return false;
    // Older scenarios identify skeletal rank and file through their resurrection marker.
    bool skeleton_found = false;
    for (const auto id : regiment->units) {
        const auto *member = FindUnit(w, id);
        if (!member || !member->alive)
            continue;
        if (member->raiseable_skeleton) {
            skeleton_found = true;
        } else {
            const auto *staff = CasterOfficer(w, id);
            if (!staff || (staff->role != 3 && staff->role != 4))
                return false;
        }
    }
    return skeleton_found;
}

std::vector<UnitId> CircleMembers(const World &w, const UnitState &caster) {
    if (!caster.alive)
        return {};
    auto roster = MagicCircleRoster(w, caster.id);
    if (roster.size() != 5)
        return {};
    const auto *anchor = FindUnit(w, roster.front());
    if (std::ranges::any_of(roster, [&](UnitId id) {
        const auto *ally = FindUnit(w, id);
        return !ally->alive || IsTimeSuspended(w, ally->regiment, ally->id) ||
               Distance(ally->pose.position, anchor->pose.position) > CircleRangeM;
    }))
        return {};
    return roster;
}

bool HasCircle(const World &w, const UnitState &caster) {
    return !CircleMembers(w, caster).empty();
}

void SetCastCircle(const World &w, const UnitState &caster, MagicCastState &cast) {
    cast.circle = SpellCircle::None;
    cast.circle_origin = {};
    const auto members = CircleMembers(w, caster);
    if (members.empty())
        return;
    cast.circle = ExplicitCircle(CasterOfficer(w, caster.id), &caster);
    if (cast.circle != SpellCircle::Power)
        return;
    for (const auto id : members)
        cast.circle_origin = cast.circle_origin + FindUnit(w, id)->pose.position;
    cast.circle_origin = cast.circle_origin * (1.f / float(members.size()));
}

Tick ManaCycle(const World &w, Tick at) {
    return at / MagicCycleTicks(w) + 1;
}

int64_t ShamanManaRoll(const World &w, UnitId id, Tick cycle) {
    constexpr uint64_t ShamanManaSalt = 0x5348414d414e4d50ull;
    constexpr uint64_t faces = ShamanManaPerCycle;
    // Keep an equal number of samples for each face.
    constexpr uint64_t limit = UINT64_MAX - UINT64_MAX % faces;
    auto salt = ShamanManaSalt;
    auto sample = DeterministicRollBits(w.seed, cycle, id, salt);
    while (sample >= limit)
        sample = DeterministicRollBits(w.seed, cycle, id, ++salt);
    return 1 + int64_t(sample % faces);
}

int64_t PersonalStableMana(const World &w, const UnitState &unit, Tick at) {
    const auto school = CasterSchool(w, unit.id);
    if (!unit.alive || school == MagicSchool::None || school == MagicSchool::Crown)
        return 0;
    if (school == MagicSchool::Time)
        return std::max<int64_t>(0, CasterOfficer(w, unit.id)->time_mana_crystals +
                                    std::min<int64_t>(0, unit.magic_mana_adjustment));
    if (IsShamanSchool(school)) {
        const Tick cycle = ManaCycle(w, at);
        // A resolution on the boundary can spend the new pool before the world tick advances.
        if (unit.shaman_mana_spent_cycle > cycle)
            return 0;
        const auto rolled = ShamanManaRoll(w, unit.id, cycle);
        // Earlier snapshots may record spending up to six from the old fixed pool.
        return unit.shaman_mana_spent_cycle == cycle
            ? std::max<int64_t>(0, rolled + unit.magic_mana_adjustment) : rolled;
    }
    const auto accrued = school == MagicSchool::Grave ? int64_t{3} : 2 + int64_t(at / MagicCycleTicks(w));
    return std::max<int64_t>(0, accrued + unit.magic_mana_adjustment);
}

int64_t StablePoolMana(const World &w, const UnitState &caster, std::span<const UnitId> circle, Tick at) {
    if (circle.empty())
        return PersonalStableMana(w, caster, at);
    int64_t total = 0;
    for (auto id : circle)
        total += PersonalStableMana(w, *FindUnit(w, id), at);
    return total;
}

bool HasSoulLantern(const World &w, const UnitState &unit) {
    // Both Grave mage profiles carry the belt lantern, including a lone necromancer.
    return unit.alive && CasterSchool(w, unit.id) == MagicSchool::Grave;
}

struct SoulLanternReserve {
    int32_t mana{}, capacity{};
};

SoulLanternReserve LanternReserve(const World &w, const UnitState &caster, std::span<const UnitId> circle, Tick at) {
    SoulLanternReserve result;
    const auto count = [&](const UnitState &owner) {
        if (HasSoulLantern(w, owner)) {
            ++result.capacity;
            result.mana += owner.soul_lantern_spent_cycle != ManaCycle(w, at);
        }
    };
    if (circle.empty())
        count(caster);
    else
        for (auto id : circle)
            count(*FindUnit(w, id));
    return result;
}

int32_t AvailableManaAt(const World &w, const UnitState &caster, std::span<const UnitId> circle, Tick at) {
    return int32_t(std::min<int64_t>(StableManaCap, StablePoolMana(w, caster, circle, at))) +
        LanternReserve(w, caster, circle, at).mana;
}

void DebitStableMana(World &w, UnitState &caster, std::span<const UnitId> circle, int64_t amount, Tick at) {
    const auto debit = [&](UnitState &owner) {
        const auto contribution = std::min(amount, PersonalStableMana(w, owner, at));
        owner.magic_mana_adjustment -= contribution;
        amount -= contribution;
    };
    if (circle.empty()) {
        debit(caster);
        return;
    }
    for (auto id : circle) {
        debit(*FindUnit(w, id));
        if (!amount)
            break;
    }
}

void ExhaustShamanMana(const World &w, UnitState &caster, Tick at) {
    caster.shaman_mana_spent_cycle = ManaCycle(w, at);
    caster.magic_mana_adjustment = -ShamanManaPerCycle;
}

void ChangeMana(World &w, UnitState &caster, int delta, Tick at) {
    if (IsTimeSuspended(w, caster.regiment, caster.id) ||
        (CasterSchool(w, caster.id) == MagicSchool::Time && delta >= 0))
        return;
    if (IsShamanSchool(CasterSchool(w, caster.id))) {
        const auto available = PersonalStableMana(w, caster, at);
        if (delta < 0 && available > 0) {
            const auto spent = std::min(-int64_t(delta), available);
            const auto cycle = ManaCycle(w, at);
            if (caster.shaman_mana_spent_cycle != cycle)
                caster.magic_mana_adjustment = 0;
            caster.shaman_mana_spent_cycle = cycle;
            caster.magic_mana_adjustment -= spent;
        }
        return;
    }
    const auto circle = CircleMembers(w, caster);
    const auto total = StablePoolMana(w, caster, circle, at);
    if (delta <= 0) {
        auto remaining = -int64_t(delta);
        const auto cycle = ManaCycle(w, at);
        const auto debit_lantern = [&](UnitState &owner) {
            if (remaining && HasSoulLantern(w, owner) && owner.soul_lantern_spent_cycle != cycle) {
                owner.soul_lantern_spent_cycle = cycle;
                --remaining;
            }
        };
        if (circle.empty())
            debit_lantern(caster);
        else
            for (auto id : circle)
                debit_lantern(*FindUnit(w, id));
        DebitStableMana(w, caster, circle, std::max<int64_t>(0, total - StableManaCap) + remaining, at);
    } else if (total < StableManaCap) {
        auto &owner = circle.empty() ? caster : *FindUnit(w, circle.front());
        owner.magic_mana_adjustment += std::min<int64_t>(delta, StableManaCap - total);
    }
}

void ChangeMana(World &w, UnitState &caster, int delta) {
    ChangeMana(w, caster, delta, w.tick);
}

bool EffectOn(const MagicEffectState &effect, RegimentId regiment, UnitId unit) {
    return effect.unit ? bool(unit) && effect.unit == unit
                       : bool(regiment) && effect.target == regiment;
}

const UnitState *BookCorpse(const World &w, const UnitState &caster, RegimentId regiment,
                            UnitId selected, float range_m) {
    const UnitState *best = nullptr;
    for (const auto &unit : w.units) {
        if (unit.regiment != regiment || (selected && unit.id != selected) || !IsHero(w, unit) ||
            !RaiseCandidate(w, caster, regiment, w.tick, range_m, unit.id, true))
            continue;
        if (!best || unit.fallen_magic_tick > best->fallen_magic_tick)
            best = &unit;
    }
    return best;
}

#include "TimeMagicTargeting.inl"

float BookGroundDistance(const BookSpellSpec &book, Vec3 origin, Vec3 point) {
    if (book.spell == SpellKind::BookWolfBlizzard)
        point.z = origin.z;
    return Distance(origin, point);
}

bool SelectBookTarget(const World &w, const UnitState &caster, const BookSpellSpec &book,
                      MagicCastState &cast) {
    const auto kind = book.spec.target;
    const auto range = CastingSpec(book.spell, EffectiveCastRangeBonus(cast), cast.circle).range_m;
    const auto origin = CastOrigin(cast, caster, w.tick);
    if (cast.spell == SpellKind::BookTimeRift) {
        const auto *enemy = FindUnit(w, cast.selected_unit);
        if (!enemy || !enemy->alive || UnitTeam(w, *enemy) == UnitTeam(w, caster) ||
            IsTimeSuspended(w, enemy->regiment, enemy->id) ||
            FindPendingTimeRift(w, enemy->id) == w.magic_casts.end())
            return false;
        cast.target = enemy->regiment;
        return true;
    }
    if (cast.spell == SpellKind::BookTimeReturn) {
        const auto *fallen = FindUnit(w, cast.selected_unit);
        if (!fallen || !IsTimeReturnTarget(w, *fallen))
            return false;
        cast.target = fallen->regiment;
        return true;
    }
    if (cast.spell == SpellKind::BookTimeStasis) {
        cast.target = {};
        cast.selected_unit = {};
        if (!Finite(cast.location) || !std::isfinite(cast.time_yaw) ||
            Distance(caster.pose.position, cast.location) > range)
            return false;
        return std::ranges::none_of(w.units, [&](const UnitState &member) {
            return member.alive && !IsInTimeCorridor(w, member.regiment) &&
                   InsideStasis(cast.location, cast.time_yaw, cast.time_length_m, cast.time_width_m,
                                member.pose.position) && FightingInStasisArea(w, member);
        });
    }
    if (book.circle_only && !HasCircle(w, caster))
        return false;
    if (AreaBear(cast.spell, cast.circle)) {
        cast.target = {};
        cast.selected_unit = {};
        cast.location = cast.circle_origin;
        return true;
    }
    if (kind == SpellTarget::Ground) {
        cast.target = {};
        cast.selected_unit = {};
        return Finite(cast.location) &&
               BookGroundDistance(book, origin, cast.location) <= range;
    }
    if (kind == SpellTarget::Structure) {
        cast.target = {};
        cast.selected_unit = {};
        return SiegeSegmentIntact(w, cast.siege_segment) &&
               IsSiegeAttacker(w, UnitTeam(w, caster)) &&
               Distance(origin, SiegeSegmentAimPoint(w, cast.siege_segment)) <=
                   range;
    }
    if (kind == SpellTarget::Self) {
        cast.selected_unit = caster.id;
        cast.target = caster.regiment;
    }
    auto *regiment = FindRegiment(w, cast.target);
    if (kind == SpellTarget::FallenAlly) {
        if (!regiment || regiment->units.empty() || regiment->team != UnitTeam(w, caster) ||
            regiment->wall_detachment)
            return false;
        const auto *corpse = BookCorpse(w, caster, regiment->id, cast.selected_unit, range);
        if (!corpse)
            return false;
        cast.selected_unit = cast.fallen_unit = corpse->id;
        return true;
    }
    auto *unit = FindUnit(w, cast.selected_unit);
    if (cast.selected_unit &&
        (!unit || !unit->alive || (regiment && unit->regiment != regiment->id)))
        return false;
    if (!unit && regiment)
        unit = FindSolitaryMonster(w, *regiment);
    if (SpellTargetsIndividual(cast.spell) && !unit && regiment) {
        float nearest = range;
        for (auto id : regiment->units) {
            const auto *candidate = FindUnit(w, id);
            if (!candidate || !candidate->alive)
                continue;
            const float distance = Distance(origin, candidate->pose.position);
            if (distance <= nearest && (!unit || distance < nearest)) {
                unit = candidate;
                nearest = distance;
            }
        }
        if (!unit)
            return false;
    }
    if (HeroTarget(kind) && !unit && regiment) {
        for (auto id : regiment->units) {
            const auto *candidate = FindUnit(w, id);
            if (candidate && candidate->alive && IsHero(w, *candidate)) {
                unit = candidate;
                break;
            }
        }
    }
    const bool monster = unit && EffectiveMonsterKind(*unit) != MonsterKind::None;
    if (monster && (!unit->alive || !SpellCanTargetMonster(cast.spell)))
        return false;
    if (!monster && HeroTarget(kind) && (!unit || !IsHero(w, *unit)))
        return false;
    if (!monster && unit && kind != SpellTarget::Self && !HeroTarget(kind) && book.action != BookAction::SingleHit &&
        (!SpellCanTargetHero(cast.spell) || (!SpellTargetsIndividual(cast.spell) && !IsHero(w, *unit))))
        return false;
    if (unit) {
        cast.target = unit->regiment;
        cast.selected_unit = unit->id;
        regiment = FindRegiment(w, cast.target);
    }
    if (!unit && (!regiment || regiment->units.empty()))
        return false;
    if (IsTimeSuspended(w, cast.target, cast.selected_unit))
        return false;
    if ((!unit || monster) &&
        (cast.spell == SpellKind::FireEdge || cast.spell == SpellKind::NatureSnare ||
         cast.spell == SpellKind::NatureBark || cast.spell == SpellKind::NatureBear) &&
        std::ranges::any_of(w.magic_effects, [&](const MagicEffectState &effect) {
            return effect.spell == cast.spell && EffectOn(effect, cast.target, cast.selected_unit);
        }))
        return false;
    if (IllusionImmune(w, book, unit, regiment))
        return false;
    if (RequiresRangedAmmunition(book.spell) && !HasRangedAttack(w, regiment, unit))
        return false;
    const bool friendly = (unit ? UnitTeam(w, *unit) : regiment->team) == UnitTeam(w, caster);
    if ((kind == SpellTarget::Ally || kind == SpellTarget::ArmyAlly ||
         kind == SpellTarget::HeroAlly) &&
        !friendly)
        return false;
    if ((kind == SpellTarget::Enemy || kind == SpellTarget::ArmyEnemy ||
         kind == SpellTarget::HeroEnemy) &&
        friendly)
        return false;
    if ((book.id == "air_tornado" || book.id == "air_hurricane") && regiment && regiment->melee_engaged)
        return false;
    if (book.id == "water_double_burden" || book.id == "water_compulsion") {
        if (!unit || CasterSchool(w, unit->id) == MagicSchool::None ||
            (cast.circle != SpellCircle::Power && HasCircle(w, *unit)))
            return false;
    }
    if (IsFireAttack(cast.spell) && !unit)
        return !FireTargets(w, origin, *regiment, range).empty();
    const Vec3 point = unit ? unit->pose.position : regiment->pose.position;
    if (book.action == BookAction::Teleport && !Finite(cast.location))
        return false;
    if (book.id == "air_teleport" ?
        (!Finite(cast.location) || Distance(origin, cast.location) > range) :
        Distance(origin, point) > range)
        return false;
    if ((IsFireAttack(cast.spell) || book.id == "grave_temptation" || book.id == "grave_death_hand") &&
        !ClearSpellPath(w, origin, point))
        return false;
    if (book.spell == SpellKind::BookGraveWingedDemon &&
        (unit ? !ClearSpellPath(w, origin, point) : FireTargets(w, origin, *regiment, range).empty()))
        return false;
    return true;
}

std::pair<int, int> TotemBands(std::string_view id) {
    if (id == "wolf_satiety" || id == "wolf_dispel")
        return {1, 5};
    if (id == "tiger_flaming_arrows")
        return {1, 4};
    if (id == "wolf_werewolf" || id == "aurochs_might")
        return {3, 5};
    if (id == "aurochs_dispel")
        return {3, 4};
    if (id == "tiger_rage" || id == "tiger_cat_eyes" || id == "aurochs_stone_squall" ||
        id == "aurochs_regeneration" || id == "aurochs_granite_armor")
        return {2, 4};
    return {2, 5};
}

BookModifiers OutcomeModifiers(const BookSpellSpec &book, int result, SpellCircle circle) {
    auto m = book.modifiers;
    const bool ring = circle == SpellCircle::Power;
    switch (book.spell) {
    case SpellKind::BookAirWindShield:
        m.ranged_defense = ring ? 6 : 4;
        break;
    case SpellKind::BookAirStrongWind:
        m.ranged_range_steps = 4;
        break;
    case SpellKind::BookIllusionDreadVision:
        m.dread_checks = ring ? 2 : 1;
        break;
    default:
        break;
    }
    if (ring) {
        switch (book.spell) {
        case SpellKind::BookFireArmor: case SpellKind::NatureBark:
            m.defense = 3;
            break;
        case SpellKind::FireEdge:
            m.power = 5;
            break;
        case SpellKind::BookAirHaste:
            m.movement = 1.625f;
            break;
        case SpellKind::BookAirTornado: case SpellKind::NatureSnare: case SpellKind::BookWaterStupor:
            m.movement = 0.f;
            break;
        case SpellKind::BookAirHurricane:
            m.attack = -5;
            m.defense = -4;
            m.movement = .5f;
            break;
        case SpellKind::BookAirWindHowl:
            m.suppress_melee_gain = true;
            break;
        case SpellKind::BookIllusionPhantom:
            m.defense = 2;
            break;
        case SpellKind::NatureBear:
            m.power = 5;
            m.defense = 3;
            break;
        case SpellKind::BookWaterAccuracy:
            m.ranged_accuracy = 5;
            break;
        default:
            break;
        }
    }
    if (book.action == BookAction::Control && result < 0) {
        m.flags |= 7;
        m.movement = 0.f;
    }
    if (book.check != BookCheck::TotemD6)
        return m;
    const bool fail = result < 0, lucky = result > 0;
    const auto id = book.id;
    if (id == "wolf_werewolf") {
        m = {};
        m.attack = m.power = m.defense = fail ? -2 : int(lucky);
    } else if (id == "wolf_satiety") {
        m = {};
        m.morale = fail ? 0.f : lucky ? -.3f : -.2f;
    } else if (id == "wolf_blizzard") {
        m = {};
        m.movement = fail ? 1.f : lucky ? 0.f : .5f;
        m.flags = fail ? 4 : 1 | 2 | 128 | (lucky ? 4 : 0);
    } else if (id == "wolf_wild_chase") {
        m = {};
        m.movement = fail ? .5f : lucky ? 2.25f : 1.75f;
    } else if (id == "tiger_flaming_arrows") {
        m = {};
        m.flags = fail ? 2 : 32768;
        m.ranged_accuracy = fail ? 0 : lucky ? -1 : -2;
    } else if (id == "tiger_rage") {
        m = {};
        m.attack = fail ? 0 : lucky ? 4 : 2;
        m.morale = fail ? -.2f : lucky ? .2f : .1f;
    } else if (id == "tiger_cat_eyes") {
        m = {};
        m.attack = fail ? 0 : lucky ? 2 : 1;
        m.ranged_accuracy = fail ? 0 : lucky ? 4 : 3;
        if (fail) {
            m.flags = 3;
            m.movement = 0.f;
        }
    } else if (id == "aurochs_might") {
        m = {};
        m.power = fail ? 0 : lucky ? 4 : 3;
        if (fail) {
            m.flags = 7;
            m.movement = .5f;
        }
    } else if (id == "aurochs_granite_armor") {
        m = {};
        m.defense = fail ? 6 : lucky ? 5 : 3;
        m.movement = fail ? 0.f : lucky ? 1.f : .5f;
        if (fail)
            m.flags = 7;
    }
    return m;
}

bool IsWolfGroundWeather(SpellKind spell) {
    return spell == SpellKind::BookWolfBlizzard || spell == SpellKind::BookWolfSatiety;
}

bool BookGroundArea(const BookSpellSpec &book, Vec3 center, Vec3 point) {
    const float x = std::abs(center.x - point.x), y = std::abs(center.y - point.y);
    if (book.id == "wolf_blizzard")
        return x <= 8.f && y <= 6.f;
    if (book.id == "wolf_satiety")
        return x <= 4.f && y <= 3.f;
    if (book.id == "fire_wall")
        return x <= 5.f && y <= 1.f;
    return x <= 5.f && y <= 5.f;
}

Obstacle BookTerrain(const BookSpellSpec &book, const MagicEffectState &effect) {
    const bool forest = book.action == BookAction::Forest;
    const bool ring = effect.circle == SpellCircle::Power;
    const float width = (ring || (book.id == "aurochs_stone_squall" && effect.result > 0)) ? 10.f : 5.f;
    const float depth = forest && ring ? 5.f : forest || effect.result > 0 ? 2.f : 1.f;
    return {effect.location.x - width,
            effect.location.y - depth,
            effect.location.x + width,
            effect.location.y + depth,
            !forest,
            forest ? TerrainFeature::Forest : TerrainFeature::StoneWall};
}

bool InsideFireWallFootprint(const Obstacle &bounds, Vec3 point) {
    return point.x >= bounds.min_x && point.x <= bounds.max_x &&
           point.y >= bounds.min_y && point.y <= bounds.max_y;
}

bool BurnAtFireWall(World &w, const MagicEffectState &effect, UnitState &unit) {
    MagicCastState check{};
    check.caster = effect.caster;
    check.spell = effect.spell;
    check.power_bonus = effect.power_bonus;
    check.circle = effect.circle;
    check.due_tick = w.tick + 1;
    if (!ApplyResistanceRoll(w, check, unit))
        return false;
    ApplyMagicWound(w, effect.caster, unit);
    return !unit.alive;
}

void CheckFireWallLanding(World &w, UnitState &unit, Vec3 from) {
    const auto &book = *FindBookSpell(SpellKind::BookFireWall);
    for (const auto &effect : w.magic_effects) {
        const auto point = unit.pose.position;
        const float clearance = effect.location.z + FireWallClearanceM;
        if (effect.spell != SpellKind::BookFireWall || point.z >= clearance)
            continue;
        const auto bounds = BookTerrain(book, effect);
        if (InsideFireWallFootprint(bounds, point) &&
            (from.z >= clearance || !InsideFireWallFootprint(bounds, from)) &&
            BurnAtFireWall(w, effect, unit))
            return;
    }
}

bool PhysicalTerrain(const BookSpellSpec &book) {
    return book.action == BookAction::Forest ||
           (book.action == BookAction::Barrier && book.id != "fire_wall");
}

void ReleaseBookEffect(World &w, const MagicEffectState &effect) {
    const auto *book = FindBookSpell(effect.spell);
    if (!book || !PhysicalTerrain(*book))
        return;
    const auto obstacle = BookTerrain(*book, effect);
    const auto entry =
        std::find(w.scenario.obstacles.rbegin(), w.scenario.obstacles.rend(), obstacle);
    if (entry != w.scenario.obstacles.rend())
        w.scenario.obstacles.erase(std::next(entry).base());
}

void InstallBookEffect(World &w, const MagicCastState &cast, const BookSpellSpec &book, int result,
                       const MagicEffectState *original = nullptr) {
    MagicEffectState effect{cast.caster, cast.target, cast.spell};
    effect.location = cast.location;
    effect.unit = cast.selected_unit;
    effect.result = result;
    effect.power_bonus = cast.power_bonus;
    effect.circle = cast.circle;
    const bool ring = effect.circle == SpellCircle::Power;
    constexpr Tick ActionDisableTicks = 200; // Ten seconds at the simulation's 20 Hz.
    const Tick cycle = MagicCycleTicks(w);
    const Tick start = w.tick + 1;
    if (original) {
        effect.expires_tick = original->expires_tick;
        effect.next_upkeep_tick = original->next_upkeep_tick;
    } else {
        if (book.spell == SpellKind::BookWaterStupor ||
            (ring && (book.spell == SpellKind::NatureSnare || book.spell == SpellKind::BookAirTornado)))
            effect.expires_tick = EffectDeadline(start, ActionDisableTicks);
        else if (book.cycles) {
            const Tick duration_scale = book.action == BookAction::DestroyStructure ||
                (ring && book.spell != SpellKind::BookNatureTermites) ? 1 : 2;
            effect.expires_tick = EffectDeadline(start, cycle * book.cycles * duration_scale);
        }
        if (book.spec.upkeep && !ring && NewBookSpell(book.spell))
            effect.next_upkeep_tick = EffectDeadline(start - start % cycle, 2 * cycle);
    }
    std::erase_if(w.magic_effects, [&](const MagicEffectState &old) {
        if (old.spell != cast.spell || old.target != effect.target || old.unit != effect.unit ||
            (book.spec.target == SpellTarget::Ground && old.caster != cast.caster))
            return false;
        ReleaseBookEffect(w, old);
        return true;
    });
    if (PhysicalTerrain(book))
        w.scenario.obstacles.push_back(BookTerrain(book, effect));
    const auto key = std::tuple{cast.target, cast.spell, effect.unit, effect.caster};
    auto where = std::ranges::lower_bound(w.magic_effects, key, {}, [](const MagicEffectState &e) {
        return std::tuple{e.target, e.spell, e.unit, e.caster};
    });
    w.magic_effects.insert(where, effect);
}

void ShiftRegiment(World &w, RegimentState &r, Vec3 offset) {
    r.pose.position = r.pose.position + offset;
    for (auto id : r.units) {
        auto *unit = FindUnit(w, id);
        unit->pose.position = unit->pose.position + offset;
        unit->slot.position = unit->slot.position + offset;
    }
    for (auto &slot : r.slots)
        slot.position = slot.position + offset;
    r.route.clear();
    r.waypoint = 0;
    r.march_lane.reset();
    r.fortress_transit.reset();
}

#include "TimeMagicEffects.inl"

UnitId ResolveBookCast(World &w, MagicCastState &cast, UnitState &caster,
                       const BookSpellSpec &book);

bool CompelBookCast(World &w, UnitState &hero, Tick tick) {
    const auto school = CasterSchool(w, hero.id);
    const bool shaman = IsShamanSchool(school);
    const Tick mana_tick = shaman ? w.tick + 1 : w.tick;
    for (auto spell : SpellsForSchool(school)) {
        const auto *book = FindBookSpell(spell);
        const auto *spec = FindSpellSpec(spell);
        if (!spec || (book && (book->action == BookAction::Compel || (book->circle_only && !HasCircle(w, hero)))))
            continue;
        const int cost = CastManaCost(w, hero, *spec);
        if (AvailableManaAt(w, hero, CircleMembers(w, hero), mana_tick) < cost)
            continue;
        for (auto &regiment : w.regiments) {
            MagicCastState cast{};
            cast.caster = hero.id;
            cast.target = regiment.id;
            cast.spell = spell;
            cast.due_tick = tick;
            cast.location = regiment.pose.position;
            SetCastCircle(w, hero, cast);
            if (UsesBookTargeting(spell, {}, cast.circle)) {
                if (!SelectBookTarget(w, hero, *book, cast))
                    continue;
                ChangeMana(w, hero, -cost, mana_tick);
                ResolveBookCast(w, cast, hero, *book);
                if (shaman && !cast.last_succeeded)
                    ExhaustShamanMana(w, hero, mana_tick);
            } else {
                if (!EligibleTarget(w, hero, regiment, spell) ||
                    spec->target == SpellTarget::FallenAlly)
                    continue;
                ChangeMana(w, hero, -cost);
                ApplySpell(w, cast, hero, regiment, nullptr);
            }
            return true;
        }
    }
    return false;
}

UnitId ResolveBookCast(World &w, MagicCastState &cast, UnitState &caster,
                       const BookSpellSpec &book) {
    if (book.spec.school == MagicSchool::Time)
        return ResolveTimeCast(w, cast, book);
    auto *regiment = FindRegiment(w, cast.target);
    auto *unit = FindUnit(w, cast.selected_unit);
    auto *first = unit                                   ? unit
                  : regiment && !regiment->units.empty() ? FindUnit(w, regiment->units.front())
                                                         : nullptr;
    const auto id = book.id;
    const bool ring = cast.circle == SpellCircle::Power;
    const auto origin = CastOrigin(cast, caster, w.tick);
    const auto range = CastingSpec(cast.spell, cast.range_bonus_m, cast.circle).range_m;
    int result = 0;
    const bool hits = book.action == BookAction::SingleHit ||
                      book.action == BookAction::FrontHits || book.action == BookAction::ChainHit;
    const uint64_t salt = SpellSalt ^ uint8_t(cast.spell);
    const auto die = DeterministicD20(w.seed, cast.due_tick, caster.id, salt);
    if (book.check == BookCheck::TotemD6) {
        const auto [low, high] = TotemBands(id);
        cast.last_die = 6;
        // Reject the two surplus d20 faces, preserving six equally likely outcomes.
        int sample = die;
        for (unsigned attempt = 1; sample > 18; ++attempt)
            sample = DeterministicD20(w.seed, cast.due_tick, caster.id, salt + attempt);
        cast.last_roll = 1 + (sample - 1) % 6;
        cast.last_threshold = low + 1;
        result = cast.last_roll <= low ? -1 : cast.last_roll <= high ? 0 : 1;
    } else if (book.check == BookCheck::CasterD20 || book.action == BookAction::Raise) {
        cast.last_roll = die;
        cast.last_threshold = std::min(20, ((id == "water_redirect" || (book.action == BookAction::Deflect && ring)) ? 14 : 10) + cast.power_bonus);
        if (die > cast.last_threshold) {
            if (book.action == BookAction::Raise && unit)
                unit->fallen_magic_tick = 0;
            return unit ? unit->id : UnitId{};
        }
    } else if (book.check == BookCheck::Resistance && !hits) {
        const auto *resister = unit ? unit : regiment ? MostResistant(w, *regiment) : nullptr;
        if (resister && !ApplyResistanceRoll(w, cast, *resister))
            return resister->id;
    }
    cast.last_succeeded = result >= 0;
    const int magnitude = std::max(1, book.magnitude);
    if (book.action == BookAction::ChainHit) {
        UnitState *victim = first;
        cast.last_succeeded = false;
        UnitId last{};
        std::vector<UnitId> struck;
        int jumps = 0;
        while (victim && victim->alive) {
            if (!ApplyResistanceRoll(w, cast, *victim, 0, jumps++))
                break;
            const auto center = victim->pose.position;
            const auto team = UnitTeam(w, *victim);
            last = victim->id;
            struck.push_back(last);
            ApplyMagicWound(w, caster.id, *victim);
            cast.last_succeeded = true;
            victim = nullptr;
            float best = 8.f;
            for (auto &candidate : w.units) {
                if (!candidate.alive || UnitTeam(w, candidate) != team ||
                    IsTimeSuspended(w, candidate.regiment, candidate.id) ||
                    std::ranges::find(struck, candidate.id) != struck.end())
                    continue;
                const float distance = Distance(candidate.pose.position, center);
                if (distance <= best && (!victim || distance < best)) {
                    best = distance;
                    victim = &candidate;
                }
            }
        }
        return last;
    }
    if (hits) {
        if (result < 0)
            return {};
        std::vector<UnitId> candidates;
        const bool fire_attack = IsFireAttack(cast.spell);
        const unsigned fire_count = fire_attack ? FrontHitCount(cast.spell, ring) : 1u;
        if (unit)
            candidates.assign(fire_count, unit->id);
        else if (regiment) {
            candidates = FireTargets(w, origin, *regiment, range);
        } else {
            for (const auto &victim : w.units)
                if (victim.alive && BookGroundArea(book, cast.location, victim.pose.position))
                    candidates.push_back(victim.id);
        }
        const auto count = fire_attack ? fire_count :
                           id == "tiger_claw" ? (result > 0 ? 3u : 2u) : unsigned(magnitude);
        cast.last_succeeded = false;
        UnitId affected{}, resisted{};
        unsigned attempt = 0;
        for (auto victim_id : std::span(candidates).first(std::min(candidates.size(), size_t(count)))) {
            auto &victim = *FindUnit(w, victim_id);
            if (!victim.alive)
                continue;
            MagicCastState check = cast;
            if ((book.check == BookCheck::Resistance || id == "tiger_claw") &&
                !ApplyResistanceRoll(w, check, victim, unit ? attempt++ : 0)) {
                if (book.check != BookCheck::TotemD6 && !affected) {
                    if (!resisted)
                        resisted = victim_id;
                    cast.last_roll = check.last_roll;
                    cast.last_threshold = check.last_threshold;
                    cast.last_roll_is_resistance = true;
                }
                continue;
            }
            if (book.check == BookCheck::Resistance) {
                cast.last_roll = check.last_roll;
                cast.last_threshold = check.last_threshold;
                cast.last_roll_is_resistance = true;
            }
            if (book.spec.school == MagicSchool::Fire || cast.spell == SpellKind::BookGraveWingedDemon ||
                cast.spell == SpellKind::BookThunderLightning)
                ApplyMagicWound(w, caster.id, victim);
            else
                ApplyMagicLethalHit(w, caster.id, victim);
            affected = victim_id;
            cast.last_succeeded = true;
            if (id == "grave_death_hand")
                ChangeMana(w, caster, 5);
        }
        return affected ? affected : resisted;
    }
    switch (book.action) {
    case BookAction::Raise:
        if (unit && regiment)
            ApplyRaise(w, *regiment, *unit);
        else
            cast.last_succeeded = false;
        break;
    case BookAction::GiveMana:
        cast.last_roll = die;
        ChangeMana(w, caster, die + (ring ? 3 : 0));
        break;
    case BookAction::TakeMana:
        if (first) {
            const auto stable = StablePoolMana(w, caster, CircleMembers(w, caster), w.tick);
            const auto capacity = int(std::max<int64_t>(0, StableManaCap - stable));
            const int amount = std::min({int(die), AvailableMana(w, first->id),
                                         capacity});
            ChangeMana(w, *first, -amount);
            ChangeMana(w, caster, amount);
            cast.last_roll = die;
            cast.last_succeeded = amount > 0;
        } else
            cast.last_succeeded = false;
        break;
    case BookAction::Heal:
        if (first) {
            const auto *original = OriginalUnit(w, first->id);
            const auto monster = EffectiveMonsterKind(*first);
            if (result < 0 && monster != MonsterKind::None) {
                ApplyMagicWound(w, caster.id, *first);
            } else if (result < 0) {
                if (first->health <= 1.f)
                    ApplyMagicLethalHit(w, caster.id, *first);
                else
                    first->health -= 1.f;
            } else if (original) {
                const int wounds_healed = result > 0 ? 2 : 1;
                const float health_healed = monster == MonsterKind::Troll || monster == MonsterKind::SiegeLizard
                    ? MonsterWoundDamage(w, *first) : 1.f;
                first->health = std::min(original->health, first->health + health_healed * wounds_healed);
                auto &wounds = first->dragon_wounds;
                for (int healed = 0; healed < wounds_healed; ++healed) {
                    if (wounds.torso)
                        --wounds.torso;
                    else if (wounds.forelegs)
                        --wounds.forelegs;
                    else if (wounds.wings)
                        --wounds.wings;
                    else if (wounds.tail)
                        --wounds.tail;
                }
            }
        }
        break;
    case BookAction::DestroyStructure:
        InstallBookEffect(w, cast, book, int(cast.siege_segment));
        break;
    case BookAction::Teleport:
    case BookAction::MoveAway: {
        const auto start = unit       ? unit->pose.position
                           : regiment ? regiment->pose.position
                                      : caster.pose.position;
        auto direction = start - caster.pose.position;
        if (book.action == BookAction::Teleport)
            direction = cast.location - start;
        if (Length(direction) < .001f)
            direction = Forward(caster.pose.yaw);
        Vec3 offset = direction * (float(magnitude) / Length(direction));
        if (id == "air_teleport") {
            offset = cast.location - start;
            if (Distance(origin, cast.location) > range ||
                !Finite(cast.location)) {
                cast.last_succeeded = false;
                break;
            }
        }
        if (book.action == BookAction::Teleport) {
            const auto destination = start + offset;
            const auto footprint = unit ? FormationFootprint{.6f, .6f} : Footprint(*regiment);
            const Pose pose{destination, unit ? unit->pose.yaw : regiment->pose.yaw};
            const auto &bounds = w.scenario.field_bounds;
            if ((bounds && (std::abs(destination.x) > bounds->half_width_m ||
                            std::abs(destination.y) > bounds->half_height_m)) ||
                !FormationTerrainFits(w, pose, footprint) ||
                std::ranges::any_of(w.regiments, [&](const auto &other) {
                    return other.id != cast.target && !other.units.empty() &&
                           RectanglesOverlap(pose, footprint, other.pose, Footprint(other));
                })) {
                cast.last_succeeded = false;
                break;
            }
        }
        if (book.action == BookAction::MoveAway && regiment) {
            if (regiment->requires_undead_leadership) {
                cast.last_succeeded = false;
                break;
            }
            regiment->panic = true;
            regiment->retreat_waypoint = regiment->rally_point;
            if (const auto &bounds = w.scenario.field_bounds) {
                const auto p = regiment->pose.position;
                const Vec3 edges[]{{-bounds->half_width_m, p.y, p.z},
                                   {bounds->half_width_m, p.y, p.z},
                                   {p.x, -bounds->half_height_m, p.z},
                                   {p.x, bounds->half_height_m, p.z}};
                regiment->retreat_waypoint = *std::ranges::min_element(edges, {}, [&](Vec3 edge) {
                    return Distance(edge, p);
                });
            }
            InstallBookEffect(w, cast, book, result);
            break;
        }
        if (unit && (book.action == BookAction::Teleport || !unit->regiment)) {
            unit->pose.position = start + offset;
            if (!unit->regiment)
                unit->slot = unit->pose;
            if (book.action == BookAction::Teleport)
                CheckFireWallLanding(w, *unit, start);
        } else if (regiment) {
            ShiftRegiment(w, *regiment, offset);
            if (book.action == BookAction::Teleport) {
                // A failed resistance roll can remove a member from the regiment.
                const auto shifted = regiment->units;
                for (auto member : shifted) {
                    auto *figure = FindUnit(w, member);
                    CheckFireWallLanding(w, *figure, figure->pose.position - offset);
                }
            }
        }
        break;
    }
    case BookAction::Deflect:
        InstallBookEffect(w, cast, book, die);
        break;
    case BookAction::Dispel:
    case BookAction::Redirect: {
        if (id == "water_redirect") {
            InstallBookEffect(w, cast, book, result);
            break;
        }
        if (result < 0)
            break;
        auto effect = std::ranges::find_if(w.magic_effects, [&](const MagicEffectState &e) {
            return EffectOn(e, cast.target, cast.selected_unit) &&
                   e.spell != SpellKind::BookNatureTermites;
        });
        if (effect == w.magic_effects.end()) {
            cast.last_succeeded = false;
            break;
        }
        const auto dispelled = *effect;
        MagicCastState redirect{};
        const auto *old_book =
            UsesBookTargeting(dispelled.spell, dispelled.unit, dispelled.circle)
                ? FindBookSpell(dispelled.spell) : nullptr;
        if (book.action == BookAction::Redirect) {
            const auto *originator = FindUnit(w, dispelled.caster);
            if (!originator || !originator->alive) {
                cast.last_succeeded = false;
                break;
            }
            redirect.caster = originator->id;
            redirect.spell = dispelled.spell;
            redirect.power_bonus = dispelled.power_bonus;
            redirect.circle = dispelled.circle;
            if (redirect.circle == SpellCircle::Power)
                redirect.circle_origin = dispelled.location;
            const auto destination = std::ranges::find_if(w.regiments, [&](const RegimentState &r) {
                if (r.id == cast.target || r.units.empty() || HasEffect(w, r.id, dispelled.spell))
                    return false;
                redirect.target = r.id;
                redirect.selected_unit = {};
                redirect.location = r.pose.position;
                if (old_book) {
                    const auto kind = old_book->spec.target;
                    if (kind == SpellTarget::Self || kind == SpellTarget::Ground ||
                        kind == SpellTarget::Structure || kind == SpellTarget::ArmyAlly ||
                        kind == SpellTarget::ArmyEnemy)
                        return false;
                    return SelectBookTarget(w, *originator, *old_book, redirect);
                }
                return EligibleTarget(w, *originator, r, dispelled.spell);
            });
            if (destination == w.regiments.end()) {
                cast.last_succeeded = false;
                break;
            }
        }
        ReleaseBookEffect(w, dispelled);
        w.magic_effects.erase(effect);
        if (book.action == BookAction::Redirect) {
            if (old_book)
                InstallBookEffect(w, redirect, *old_book, dispelled.result, &dispelled);
            else
                MaintainEffect(w, redirect);
        }
        if (result > 0 && FindSpellSpec(dispelled.spell)->power >= 1)
            ChangeMana(w, caster, 1);
        break;
    }
    case BookAction::DepleteAmmo:
        if (regiment) {
            for (auto member : regiment->units) {
                auto &soldier = *FindUnit(w, member);
                if (soldier.ammunition)
                    soldier.ammunition_remaining = 0;
            }
        }
        InstallBookEffect(w, cast, book, result);
        break;
    case BookAction::Control:
        // Hierarchy leaves and attached heroes share their regiment's allegiance. In that case
        // take the figure out of its normal combat and have it strike its former allies each cycle.
        InstallBookEffect(w, cast, book, -1);
        break;
    case BookAction::Compel:
        cast.last_succeeded = first && CompelBookCast(w, *first, cast.due_tick);
        break;
    default:
        if (result < 0 && (book.action == BookAction::Barrier || book.action == BookAction::Forest))
            break;
        if (id == "air_tornado" && regiment) {
            regiment->cohesion = std::max(0.f, regiment->cohesion - .4f);
            regiment->disordered = true;
            const auto across = Right(regiment->pose.yaw);
            const auto ahead = Forward(regiment->pose.yaw);
            const auto scattered_members = regiment->units;
            for (auto member : scattered_members) {
                auto *figure = FindUnit(w, member);
                if (!figure->alive || figure->troop == UnitTroop::Mounted ||
                    figure->platform != BattlePlatform::None || IsTimeSuspended(w, figure->regiment, member))
                    continue;
                const Vec3 from = figure->pose.position;
                const Vec3 radial = from - regiment->pose.position;
                const float sideways = Dot(radial, across);
                const float longitudinal = Dot(radial, ahead);
                const Vec3 offset = across * (std::abs(sideways) < .05f ? (member.value % 2 ? 4.f : -4.f)
                                                                       : std::copysign(4.f, sideways)) +
                    ahead * (std::clamp(longitudinal, -1.5f, 1.5f) + (member.value % 4 < 2 ? 2.f : -2.f));
                auto destination = from + offset;
                const float radius = regiment->formation.body_radius_m;
                if (const auto &bounds = w.scenario.field_bounds) {
                    const auto inset = TerrainFieldInset(*bounds, 0.f, radius, radius);
                    destination.x = std::clamp(destination.x, -inset.x, inset.x);
                    destination.y = std::clamp(destination.y, -inset.y, inset.y);
                }
                const float clear = UnitTerrainLimit(w, from, destination, radius);
                figure->pose.position = from + (destination - from) * clear;
                CheckFireWallCrossing(w, *figure, from);
            }
        }
        if (ring && book.spell == SpellKind::BookWaterDoubleBurden && unit && HasCircle(w, *unit))
            result = 1;
        if (ring && book.spell == SpellKind::BookIllusionBlindness && regiment && !unit) {
            regiment->cohesion = std::max(0.f, regiment->cohesion - .4f);
            regiment->disordered = true;
        }
        if (id == "fire_wall") {
            MagicEffectState wall{cast.caster, {}, cast.spell};
            wall.location = cast.location;
            wall.circle = cast.circle;
            const auto bounds = BookTerrain(book, wall);
            for (auto &victim : w.units) {
                const auto point = victim.pose.position;
                if (!victim.alive || point.z >= wall.location.z + FireWallClearanceM ||
                    !InsideFireWallFootprint(bounds, point))
                    continue;
                auto check = cast;
                if (ApplyResistanceRoll(w, check, victim))
                    ApplyMagicWound(w, caster.id, victim);
            }
        }
        if (result < 0 && id == "wolf_satiety") {
            for (auto &pack : w.regiments) {
                if (pack.units.empty() || Distance(pack.pose.position, cast.location) > 20.f)
                    continue;
                const bool wolves = std::ranges::any_of(w.magic_effects, [&](const auto &effect) {
                    return effect.spell == SpellKind::BookWolfWerewolf && effect.target == pack.id;
                });
                if (!wolves)
                    continue;
                const RegimentState *victim = nullptr;
                for (const auto &other : w.regiments) {
                    if (other.team == pack.team || other.units.empty() ||
                        !BookGroundArea(book, cast.location, other.pose.position))
                        continue;
                    if (!victim || Distance(pack.pose.position, other.pose.position) <
                                       Distance(pack.pose.position, victim->pose.position))
                        victim = &other;
                }
                if (victim) {
                    pack.ai_action = OrderType::Attack;
                    pack.ai_target = victim->id;
                    pack.route = {victim->pose};
                    pack.waypoint = 0;
                }
            }
        }
        if (result < 0 && id == "wolf_blizzard") {
            auto failed = cast;
            failed.target = caster.regiment;
            failed.selected_unit = caster.id;
            InstallBookEffect(w, failed, book, result);
        } else
            InstallBookEffect(w, cast, book, result);
        break;
    }
    return first ? first->id : UnitId{};
}

RegimentState *NearbyAlternative(World &w, RegimentId old, Vec3 from, float range, int team) {
    RegimentState *best = nullptr;
    for (auto &r : w.regiments) {
        if (r.id == old || r.units.empty() || r.team != team)
            continue;
        const float distance = Distance(from, r.pose.position);
        if (distance <= range && (!best || distance < range)) {
            best = &r;
            range = distance;
        }
    }
    return best;
}

UnitId ResolveWithReactions(World &w, MagicCastState &cast, UnitState &caster,
                            RegimentState *target, UnitState *corpse) {
    const auto *book = UsesBookTargeting(cast.spell, cast.selected_unit, cast.circle) ? FindBookSpell(cast.spell) : nullptr;
    const auto resolve = [&](MagicCastState &state, RegimentState *r) -> UnitId {
        return book ? ResolveBookCast(w, state, caster, *book)
                    : ApplySpell(w, state, caster, *r, corpse);
    };
    const auto counter = std::ranges::find_if(w.magic_effects, [&](const MagicEffectState &effect) {
        if (effect.spell != SpellKind::BookWaterDeflect && effect.spell != SpellKind::BookWaterRedirect)
            return false;
        if (EffectOn(effect, caster.regiment, caster.id))
            return true;
        if (effect.circle != SpellCircle::Power || cast.circle == SpellCircle::None)
            return false;
        const auto roster = MagicCircleRoster(w, caster.id);
        return std::ranges::find(roster, effect.unit) != roster.end();
    });
    if (counter != w.magic_effects.end()) {
        const auto reaction = counter->spell;
        const bool power_counter = counter->circle == SpellCircle::Power;
        if (cast.circle == SpellCircle::None || power_counter) {
            const bool deflects = counter->result <= (cast.circle == SpellCircle::None && power_counter ? 14 : 10) +
                                  counter->power_bonus;
            w.magic_effects.erase(counter);
            if (reaction == SpellKind::BookWaterDeflect)
                return deflects ? UnitId{} : resolve(cast, target);
            if (target && !corpse) {
                if (auto *other = NearbyAlternative(w, target->id, target->pose.position, 100000.f,
                                                    target->team)) {
                    cast.target = other->id;
                    cast.selected_unit = {};
                    if (book && !SelectBookTarget(w, caster, *book, cast))
                        return {};
                    target = other;
                }
            }
        }
    }
    const auto mirror = std::ranges::find_if(w.magic_effects, [&](const MagicEffectState &effect) {
        return effect.spell == SpellKind::BookWaterMirrorArmor &&
               EffectOn(effect, cast.target, cast.selected_unit);
    });
    const auto *figure = FindUnit(w, cast.selected_unit);
    const auto *mirror_owner =
        mirror == w.magic_effects.end() ? nullptr : FindUnit(w, mirror->caster);
    const bool reflect = mirror_owner && !corpse && (target || figure) &&
                         (!book || book->spec.school != MagicSchool::Time) &&
                         UnitTeam(w, *mirror_owner) != UnitTeam(w, caster);
    RegimentState *other =
        reflect ? NearbyAlternative(w, cast.target,
                                    figure ? figure->pose.position : target->pose.position,
                                    mirror->circle == SpellCircle::Power ? 50.f : 30.f,
                                    UnitTeam(w, caster))
                : nullptr;
    const auto affected = resolve(cast, target);
    if (other && !other->units.empty() && (!book || !IllusionImmune(w, *book, nullptr, other)) &&
        (!book || (book->action != BookAction::Compel && book->action != BookAction::Control))) {
        MagicCastState copy = cast;
        copy.target = other->id;
        copy.selected_unit =
            HeroTarget(FindSpellSpec(copy.spell)->target) ? other->units.front() : UnitId{};
        copy.last_succeeded = false;
        resolve(copy, other);
    }
    return affected;
}
