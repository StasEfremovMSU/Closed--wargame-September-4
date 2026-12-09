// Included in Magic.cpp so automatic casts use the same private rules as manual casts.
constexpr Tick MagicDecisionTicks = 20;
constexpr float MagicAiContactM = 60.f;
constexpr float MagicAiSupportM = 32.f;

bool PlayerReservesMage(const World &w, const UnitState &mage) {
    return mage.control == ControlMode::PlayerControlled || mage.id == w.controlled ||
           CanDirectSpellCaster(w, mage.id);
}

bool CanAutoCast(const World &w, UnitId id, SpellKind spell) {
    const auto *caster = FindUnit(w, id);
    if (!w.scenario.rules.automatic_magic || !caster || !caster->alive ||
        CasterSchool(w, id) == MagicSchool::Time || PlayerReservesMage(w, *caster))
        return false;
    if (const auto *book = FindBookSpell(spell); book && book->circle_only) {
        const auto members = CircleMembers(w, *caster);
        return members.size() == 5 && std::ranges::none_of(members, [&](UnitId member) {
            return PlayerReservesMage(w, *FindUnit(w, member));
        });
    }
    return true;
}

int CastManaCost(const World &w, const UnitState &caster, const SpellSpec &spec) {
    return spec.mana_cost * ((MagicModifiers(w, caster.regiment, caster.id).flags & 2048) ? 2 : 1);
}

struct MagicAiThreat {
    Vec3 point{};
    const RegimentState *regiment{};
    const UnitState *hero{};
};

const MagicAiThreat *NearestMagicThreat(std::span<const MagicAiThreat> threats, Vec3 point,
                                         float limit, bool require_mage = false) {
    const MagicAiThreat *nearest = nullptr;
    for (const auto &threat : threats) {
        if (require_mage && !threat.hero)
            continue;
        const float distance = Distance(point, threat.point);
        if (distance < limit) {
            nearest = &threat;
            limit = distance;
        }
    }
    return nearest;
}

float MissingHealth(const World &w, const UnitState &unit) {
    const auto *original = OriginalUnit(w, unit.id);
    return original ? original->health - unit.health : 0.f;
}

bool DispelHelps(const World &w, const Command &command, int team) {
    // Resolution dispels the first matching effect, so only consider that one.
    const auto effect = std::ranges::find_if(w.magic_effects, [&](const MagicEffectState &entry) {
        return EffectOn(entry, command.regiment, command.target) && entry.spell != SpellKind::BookNatureTermites;
    });
    if (effect == w.magic_effects.end())
        return false;
    const auto *book = FindBookSpell(effect->spell);
    if (effect->result < 0 && (!book || book->action != BookAction::Control))
        return false;
    const auto *owner = FindUnit(w, effect->caster);
    return owner && UnitTeam(w, *owner) != team;
}

bool MagicAlreadyPlanned(const World &w, const Command &command) {
    if (std::ranges::any_of(w.magic_casts, [&](const MagicCastState &cast) {
            return cast.due_tick && cast.spell == command.spell && cast.target == command.regiment &&
                   cast.selected_unit == command.target && cast.siege_segment == command.siege_segment &&
                   (FindSpellSpec(command.spell)->target != SpellTarget::Ground ||
                    Distance(cast.location, command.pose.position) < 7.f);
        }))
        return true;
    if (!IsMaintainedSpell(command.spell))
        return false;
    const auto spec = FindSpellSpec(command.spell);
    return std::ranges::any_of(w.magic_effects, [&](const MagicEffectState &effect) {
        if (effect.spell != command.spell)
            return false;
        if (spec->target == SpellTarget::Structure)
            return effect.result == int(command.siege_segment);
        if (spec->target == SpellTarget::Ground)
            return Distance(effect.location, command.pose.position) < 7.f;
        return effect.caster == command.unit || EffectOn(effect, command.regiment, command.target);
    });
}

float MagicAiTargetValue(const World &w, const UnitState &caster, const SpellSpec &spec,
                         const BookSpellSpec *book, const RegimentState *regiment, const UnitState *hero,
                         std::span<const MagicAiThreat> threats, Command &command) {
    const int team = UnitTeam(w, caster);
    const bool friendly = hero ? UnitTeam(w, *hero) == team : regiment && regiment->team == team;
    const auto *nearby = NearestMagicThreat(threats, command.pose.position, MagicAiSupportM);
    const auto threatened_by_magic = [&] {
        const auto *mage = NearestMagicThreat(threats, command.pose.position, MagicAiSupportM, true);
        return mage && AvailableMana(w, mage->hero->id) > 0;
    };
    if (!book) {
        if (!regiment || !nearby || !friendly)
            return 0.f;
        if (command.spell == SpellKind::Ward)
            return 16.f * (1.f - regiment->cohesion) + 10.f * (1.f - regiment->morale);
        if (command.spell == SpellKind::Mend) {
            float wounded = 0.f;
            for (auto id : regiment->units)
                wounded += MissingHealth(w, *FindUnit(w, id)) > 0.001f;
            return 5.f * std::min(wounded, 5.f);
        }
        return 0.f;
    }

    switch (book->action) {
    case BookAction::Raise:
        return 25.f;
    case BookAction::GiveMana:
        return AvailableMana(w, caster.id) <= 15 ? 16.f : 0.f;
    case BookAction::TakeMana:
        return hero && AvailableMana(w, hero->id) >= spec.mana_cost ? 26.f : 0.f;
    case BookAction::Heal:
        return friendly && hero && MissingHealth(w, *hero) > 0.001f
            ? 16.f + 2.f * std::min(MissingHealth(w, *hero), 4.f) : 0.f;
    case BookAction::Dispel:
        return DispelHelps(w, command, team) ? 28.f : 0.f;
    case BookAction::Compel:
    case BookAction::Deflect:
        return !friendly && hero && AvailableMana(w, hero->id) >= 2 ? 19.f : 0.f;
    case BookAction::Redirect:
        if (command.spell == SpellKind::BookWaterRedirect)
            return !friendly && hero && AvailableMana(w, hero->id) >= 2 ? 23.f : 0.f;
        return DispelHelps(w, command, team) ? 28.f : 0.f;
    case BookAction::Teleport: {
        // Move a threatened ally away from the nearest enemy.
        if (!friendly || !nearby || Distance(command.pose.position, nearby->point) > 12.f ||
            !(hero ? MissingHealth(w, *hero) > 0.001f : regiment && regiment->panic))
            return 0.f;
        const Vec3 retreat = command.pose.position - nearby->point;
        if (Length(retreat) < .001f)
            return 0.f;
        const float travel = command.spell == SpellKind::BookAirTeleport ? 12.f : float(book->magnitude);
        command.pose.position = command.pose.position + retreat * (travel / Length(retreat));
        return 30.f;
    }
    case BookAction::Reflect:
        return friendly && threatened_by_magic() ? 20.f : 0.f;
    case BookAction::FrontHits:
    case BookAction::SingleHit:
    case BookAction::ChainHit: {
        if (friendly)
            return 0.f;
        if (command.spell == SpellKind::BookGraveWingedDemon) {
            if (hero && (IsHero(w, *hero) || EffectiveRangedAttack(w, *hero)))
                return 120.f;
            return 100.f;
        }
        const auto hits = hero ? std::size_t{1} : regiment ? FireTargets(w, caster, *regiment, spec).size() : 0;
        const int expected = book->action == BookAction::ChainHit ? 3 : std::max(1, book->magnitude);
        const float hero_value = hero && CasterSchool(w, hero->id) != MagicSchool::None ? 8.f : 0.f;
        return hits ? 16.f + hero_value + 5.f * float(std::min(hits, size_t(expected))) : 0.f;
    }
    case BookAction::Status:
        if (command.spell == SpellKind::BookAirStrongWind)
            return HasRangedAttack(w, regiment, hero) && (!friendly || nearby) ? 18.f : 0.f;
        if (command.spell == SpellKind::BookWaterDoubleBurden)
            return !friendly && hero && AvailableMana(w, hero->id) >= 2 ? 19.f : 0.f;
        if (!friendly)
            return regiment && regiment->panic ? 7.f : 14.f + float(spec.power);
        if (command.spell == SpellKind::BookGravePoisonWeapon && HasRangedAttack(w, regiment, hero)) {
            // An archer can make immediate use of poison without first closing to melee.
            if (NearestMagicThreat(threats, command.pose.position, spec.range_m))
                return 55.f;
        }
        if (!nearby)
            return 0.f;
        if (book->modifiers.ranged_accuracy || (book->modifiers.flags & 32768))
            return HasRangedAttack(w, regiment, hero) ? 19.f : 0.f;
        if (book->modifiers.resistance)
            return threatened_by_magic() ? 18.f : 0.f;
        if (command.spell == SpellKind::BookAirWindShield)
            return HasRangedAttack(w, nearby->regiment, nearby->hero) ? 18.f : 0.f;
        if (regiment && regiment->melee_engaged && book->modifiers.movement > 1.f)
            return 0.f;
        return regiment && regiment->melee_engaged ? 21.f : 14.f;
    case BookAction::MoveAway:
    case BookAction::Control:
        return friendly || (regiment && regiment->panic) ? 0.f : 24.f;
    case BookAction::DepleteAmmo:
        return !friendly && HasRangedAttack(w, regiment, hero) ? 21.f : 0.f;
    case BookAction::Barrier:
    case BookAction::Forest:
    case BookAction::DestroyStructure:
        return 0.f; // These use a point or siege segment, scored separately.
    }
    return 0.f;
}

float MagicAiGroundValue(const World &w, const UnitState &caster, const BookSpellSpec &book,
                         const MagicAiThreat &threat, Vec3 &point) {
    const int team = UnitTeam(w, caster);
    point = threat.point;
    if (book.action == BookAction::Forest) {
        if (!HasRangedAttack(w, threat.regiment, threat.hero))
            return 0.f;
        point = caster.pose.position + (point - caster.pose.position) * .35f;
    } else if (book.spell == SpellKind::BookAurochsStoneSquall) {
        point = threat.point + (caster.pose.position - threat.point) * .25f;
    }
    if (std::ranges::any_of(w.units, [&](const UnitState &unit) {
            if (!unit.alive || UnitTeam(w, unit) != team)
                return false;
            // Blizzard and walls can also catch moving friendly troops.
            const float margin = book.spell == SpellKind::BookAurochsStoneSquall ? 10.f : 5.f;
            return BookGroundArea(book, point, unit.pose.position) ||
                   Distance(point, unit.pose.position) < margin;
        }))
        return 0.f;
    return book.action == BookAction::Forest ? 12.f : 17.f;
}

std::optional<Command> PickAutomaticSpell(const World &w, const UnitState &caster) {
    const int team = UnitTeam(w, caster);
    const auto school = CasterSchool(w, caster.id);
    constexpr Tick demon_opening_ticks = 600; // Thirty seconds at normal battle playback.
    const auto demon = SpellKind::BookGraveWingedDemon;
    const auto demon_base = school == MagicSchool::Grave ? PreviewSpellCast(w, caster.id, demon) : SpellCastPreview{};
    const int demon_boost_budget = std::clamp(demon_base.mana - demon_base.mana_cost, 0, StableManaCap);
    const float demon_range = demon_base.range_m + (demon_base.minimum_range_mana
        ? SpellRangeBoostM * float(demon_boost_budget / demon_base.minimum_range_mana) : 0.f);
    std::vector<MagicAiThreat> threats;
    std::vector<const UnitState *> heroes;
    const auto local = [&](Vec3 point) {
        return Distance(point, caster.pose.position) <= std::max(MagicAiContactM, demon_range);
    };
    for (const auto &regiment : w.regiments)
        if (regiment.team != team && !regiment.units.empty() && local(regiment.pose.position))
            threats.push_back({regiment.pose.position, &regiment, nullptr});
    const auto add_hero = [&](const UnitState &unit) {
        if (unit.alive && local(unit.pose.position))
            heroes.push_back(&unit);
    };
    for (const auto &officer : w.officers)
        if (const auto *unit = FindUnit(w, officer.unit))
            add_hero(*unit);
    for (const auto &unit : w.units)
        if (IsElephant(unit.platform))
            add_hero(unit);
    std::ranges::sort(heroes, {}, &UnitState::id);
    heroes.erase(std::unique(heroes.begin(), heroes.end()), heroes.end());
    for (const auto *hero : heroes)
        if (UnitTeam(w, *hero) != team)
            threats.push_back({hero->pose.position, nullptr, hero});
    // No speculative buffs or mana expenditure while armies are out of contact.
    if (threats.empty())
        return {};

    std::optional<Command> best;
    float best_value = 0.f;
    for (const auto spell : SpellsForSchool(school)) {
        const auto &spec = *FindSpellSpec(spell);
        const auto *book = FindBookSpell(spell);
        const int base_cost = CastManaCost(w, caster, spec);
        const int mana = SpellAvailableMana(w, caster.id, spell);
        if (!CanAutoCast(w, caster.id, spell) || mana < base_cost)
            continue;
        const auto consider = [&](RegimentId regiment, UnitId unit, Vec3 point, uint32_t segment, float ground_value) {
            const float distance = Distance(caster.pose.position, point);
            if (spell == demon ? distance > demon_range :
                distance > MagicAiContactM || (spec.target != SpellTarget::FallenAlly && distance > spec.range_m))
                return;
            // A deployed circle becomes a demon priority once fighting reaches it.
            // Independent commanders and other targets retain the book's boosted range.
            if (spell == demon && regiment && w.tick < demon_opening_ticks) {
                const auto *formation = FindRegiment(w, regiment);
                if (formation && IsIntactMagicCircleRegiment(w, *formation) && distance > 12.f &&
                    !std::ranges::any_of(w.regiments, [&](const RegimentState &ally) {
                        return ally.team == team && !ally.units.empty() && Distance(ally.pose.position, point) <= 12.f;
                    }))
                    return;
            }
            Command command{};
            command.kind = CommandKind::CastSpell;
            command.unit = caster.id;
            command.spell = spell;
            command.regiment = regiment;
            command.target = unit;
            command.pose.position = point;
            command.siege_segment = segment;
            float utility = ground_value;
            if (regiment || unit)
                utility = MagicAiTargetValue(w, caster, spec, book, FindRegiment(w, regiment),
                                             FindUnit(w, unit), threats, command);
            if (utility <= 0.f)
                return;
            utility -= .7f * float(base_cost) + .5f * float(spec.upkeep) + .07f * distance;
            if (utility <= best_value || MagicAlreadyPlanned(w, command))
                return;
            if (!CanTargetSpell(w, command)) {
                if (spell != demon || !demon_base.minimum_range_mana)
                    return;
                command.spell_boost = SpellBoost::Range;
                const int step = demon_base.minimum_range_mana;
                const auto extra_steps = int(std::ceil((distance - demon_base.range_m) / SpellRangeBoostM));
                const int minimum = std::max(step, step * extra_steps);
                for (command.spell_extra_mana = minimum; command.spell_extra_mana <= demon_boost_budget;
                     command.spell_extra_mana += step) {
                    if (CanTargetSpell(w, command))
                        break;
                }
                if (command.spell_extra_mana > demon_boost_budget)
                    return;
                utility -= .7f * float(command.spell_extra_mana);
                if (utility <= best_value)
                    return;
            }
            best = command;
            best_value = utility;
        };
        if (spec.target == SpellTarget::Ground) {
            for (const auto &threat : threats) {
                Vec3 point;
                const float value = MagicAiGroundValue(w, caster, *book, threat, point);
                consider({}, {}, point, 0, value);
            }
        } else if (spec.target == SpellTarget::Structure) {
            for (uint32_t segment = 1; segment <= w.siege_segments.size(); ++segment)
                if (SiegeSegmentIntact(w, segment))
                    consider({}, {}, SiegeSegmentAimPoint(w, segment), segment, 25.f);
        } else if (spec.target == SpellTarget::Self) {
            consider(caster.regiment, caster.id, caster.pose.position, 0, 0.f);
        } else {
            if (!HeroTarget(spec.target))
                for (const auto &regiment : w.regiments)
                    consider(regiment.id, {}, regiment.pose.position, 0, 0.f);
            if (HeroTarget(spec.target) || spec.target == SpellTarget::Any || spell == demon)
                for (const auto *hero : heroes)
                    if (HeroTarget(spec.target) || !hero->regiment || spell == demon)
                        consider(hero->regiment, hero->id, hero->pose.position, 0, 0.f);
            if (spell == demon)
                for (const auto &unit : w.units)
                    if (unit.alive && UnitTeam(w, unit) != team && EffectiveRangedAttack(w, unit) &&
                        local(unit.pose.position))
                        consider(unit.regiment, unit.id, unit.pose.position, 0, 0.f);
        }
    }
    return best;
}
