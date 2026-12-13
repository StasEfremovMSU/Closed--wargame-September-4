// Included in Magic.cpp so automatic casts use the same private rules as manual casts.
constexpr Tick MagicDecisionTicks = 20;
constexpr float MagicAiContactM = 60.f;
constexpr float MagicAiSupportM = 32.f;

bool PlayerReservesMage(const World &w, const UnitState &mage) {
    return mage.control == ControlMode::PlayerControlled || mage.id == w.controlled ||
           CanDirectSpellCaster(w, mage.id);
}

bool ManualPowerRing(const World &w, const UnitState &mage) {
    return w.scenario.rules.manual_power_ring_team == UnitTeam(w, mage) &&
           ExplicitCircle(CasterOfficer(w, mage.id), &mage) == SpellCircle::Power;
}

bool DeathRingAtFullMana(const World &w, const UnitState &member) {
    if (w.scenario.rules.stationary_death_ring_team == UnitTeam(w, member) || !member.regiment ||
        ExplicitCircle(CasterOfficer(w, member.id), &member) != SpellCircle::Death)
        return false;
    const auto circle = CircleMembers(w, member);
    if (circle.empty())
        return false;
    const auto lanterns = LanternReserve(w, member, circle, w.tick);
    // The full Death Ring needs 30 stable mana and all five charged lanterns.
    return lanterns.mana == 5 && StablePoolMana(w, member, circle, w.tick) >= StableManaCap;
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
    const auto *spec = FindSpellSpec(command.spell);
    const auto same_area = [&](Vec3 center) {
        return command.spell == SpellKind::BookWolfBlizzard
            ? BookGroundArea(*FindBookSpell(command.spell), center, command.pose.position)
            : Distance(center, command.pose.position) < 7.f;
    };
    if (std::ranges::any_of(w.magic_casts, [&](const MagicCastState &cast) {
            return cast.due_tick && cast.spell == command.spell && cast.target == command.regiment &&
                   cast.selected_unit == command.target && cast.siege_segment == command.siege_segment &&
                   (spec->target != SpellTarget::Ground || same_area(cast.location));
        }))
        return true;
    if (!IsMaintainedSpell(command.spell))
        return false;
    return std::ranges::any_of(w.magic_effects, [&](const MagicEffectState &effect) {
        if (effect.spell != command.spell)
            return false;
        if (spec->target == SpellTarget::Structure)
            return effect.result == int(command.siege_segment);
        if (spec->target == SpellTarget::Ground)
            return !effect.unit && same_area(effect.location);
        return effect.caster == command.unit || EffectOn(effect, command.regiment, command.target);
    });
}

float MagicAiTargetValue(const World &w, const UnitState &caster, const SpellSpec &spec,
                         const BookSpellSpec *book, const RegimentState *regiment, const UnitState *hero,
                         std::span<const MagicAiThreat> threats, Command &command,
                         Vec3 origin, bool power_ring) {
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
            float recovered = 0.f;
            for (const auto id : regiment->units) {
                const auto *unit = FindUnit(w, id);
                const auto *original = OriginalUnit(w, id);
                if (unit->alive && original && original->health > 0.f)
                    recovered += std::clamp(1.f - unit->health / original->health, 0.f, MendRecoveryFraction);
            }
            return 5.f * std::min(recovered / MendRecoveryFraction, 5.f);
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
            if (hero && (IsHero(w, *hero) || EffectiveMonsterKind(*hero) != MonsterKind::None || EffectiveRangedAttack(w, *hero)))
                return 120.f;
            return 100.f;
        }
        const bool fire_attack = IsFireAttack(command.spell);
        const auto hits = hero || (regiment && SpellTargetsIndividual(command.spell))
            ? std::size_t{1} : regiment ? FireTargets(w, origin, *regiment, spec.range_m).size() : 0;
        const auto expected = fire_attack ? FrontHitCount(command.spell, power_ring) :
            book->action == BookAction::ChainHit ? 3u : unsigned(std::max(1, book->magnitude));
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
    const bool weather = IsWolfGroundWeather(book.spell);
    const UnitState *solo = threat.hero;
    if (weather) {
        if (solo) {
            const auto *regiment = FindRegiment(w, solo->regiment);
            if (regiment && !FindSolitaryMonster(w, *regiment))
                return 0.f; // Formed troops already have a threat at the regiment marker.
        } else if ((solo = FindSolitaryMonster(w, *threat.regiment))) {
            point = solo->pose.position;
        }
    } else if (book.action == BookAction::Forest) {
        if (!HasRangedAttack(w, threat.regiment, threat.hero))
            return 0.f;
        point = caster.pose.position + (point - caster.pose.position) * .35f;
    } else if (book.spell == SpellKind::BookAurochsStoneSquall) {
        point = threat.point + (caster.pose.position - threat.point) * .25f;
    }
    if (std::ranges::any_of(w.units, [&](const UnitState &unit) {
            if (!unit.alive || UnitTeam(w, unit) != team)
                return false;
            // Moving friendly figures can bring their regiment into the weather during windup.
            const float margin = book.spell == SpellKind::BookAurochsStoneSquall ? 10.f : 5.f;
            const auto *r = weather ? FindRegiment(w, unit.regiment) : nullptr;
            const auto position = r && !FindSolitaryMonster(w, *r) ? r->pose.position : unit.pose.position;
            return BookGroundArea(book, point, position) || Distance(point, unit.pose.position) < margin;
        }))
        return 0.f;
    if (book.action == BookAction::Forest)
        return 12.f;
    if (book.action == BookAction::Barrier && book.spell != SpellKind::BookFireWall)
        return 17.f;

    // Weather catches the entire formed regiment. Other ground spells catch each figure separately.
    const auto caught = [&](const UnitState &unit) {
        return unit.alive && (weather || BookGroundArea(book, point, unit.pose.position));
    };
    const auto affected = solo ? std::ptrdiff_t(solo->alive && BookGroundArea(book, point, solo->pose.position)) :
        std::ranges::count_if(threat.regiment->units, [&](UnitId id) { return caught(*FindUnit(w, id)); });
    return affected ? 17.f + 2.5f * float(std::min<std::ptrdiff_t>(affected - 1, 5)) : 0.f;
}

std::optional<Command> PickAutomaticSpell(const World &w, const UnitState &caster, bool grave_attack = false) {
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
    const auto spells = SpellsForSchool(CasterSchool(w, caster.id));
    MagicCastState cast{};
    SetCastCircle(w, caster, cast);
    const auto origin = CastOrigin(cast, caster);
    const bool power_ring = cast.circle == SpellCircle::Power;
    const bool independent_demon = cast.circle != SpellCircle::Death;
    const bool shaman = IsShamanSchool(school);
    const auto shaman_mana = shaman ? PersonalStableMana(w, caster, w.tick + 1) : 0;
    const auto can_cast = [&](SpellKind spell, int cost) {
        return CanAutoCast(w, caster.id, spell) &&
            (shaman ? shaman_mana : SpellAvailableMana(w, caster.id, spell)) >= cost;
    };
    const auto *blizzard = school == MagicSchool::Wolf ? FindBookSpell(SpellKind::BookWolfBlizzard) : nullptr;
    const float blizzard_range = blizzard ? FindSpellSpec(blizzard->spell)->range_m : 0.f;
    const auto in_blizzard_range = [&](Vec3 point) {
        return blizzard && BookGroundDistance(*blizzard, origin, point) <= blizzard_range;
    };
    float contact_range = grave_attack ? FindSpellSpec(SpellKind::BookGraveWeakness)->range_m : MagicAiContactM;
    if (independent_demon)
        contact_range = std::max(contact_range, demon_range);
    if (power_ring) {
        for (const auto spell : spells) {
            const auto spec = CastingSpec(spell, 0.f, cast.circle);
            const bool offensive = spec.target == SpellTarget::Enemy || spec.target == SpellTarget::HeroEnemy ||
                spec.target == SpellTarget::ArmyEnemy || spell == SpellKind::BookFirePillar ||
                spell == SpellKind::BookFireWall || spell == SpellKind::BookAirStrongWind;
            if (offensive && spec.range_m < UnlimitedSpellRange && spec.range_m > contact_range &&
                can_cast(spell, CastManaCost(w, caster, spec)))
                contact_range = spec.range_m;
        }
    }
    const auto local = [&](Vec3 point) { return Distance(point, origin) <= contact_range; };
    const auto regiment_in_contact = [&](const RegimentState &regiment) {
        return local(regiment.pose.position) || (power_ring && std::ranges::any_of(regiment.units, [&](UnitId id) {
            return local(FindUnit(w, id)->pose.position);
        }));
    };
    for (const auto &regiment : w.regiments) {
        if (regiment.team == team || regiment.units.empty())
            continue;
        auto point = regiment.pose.position;
        // A wall detachment's anchor can still mark a different tower or the
        // far end of the gate. Aim at a live figure's current station.
        if (blizzard && regiment.wall_detachment) {
            float nearest = blizzard_range;
            for (const auto id : regiment.units) {
                const auto *defender = FindUnit(w, id);
                if (!defender || !defender->alive)
                    continue;
                const float gap = BookGroundDistance(*blizzard, origin, defender->pose.position);
                if (gap <= nearest) {
                    point = defender->pose.position;
                    nearest = gap;
                }
            }
        }
        if (regiment_in_contact(regiment) || in_blizzard_range(point))
            threats.push_back({point, &regiment, nullptr});
    }
    const auto add_hero = [&](const UnitState &unit) {
        if (unit.alive && local(unit.pose.position))
            heroes.push_back(&unit);
    };
    for (const auto &officer : w.officers)
        if (const auto *unit = FindUnit(w, officer.unit))
            add_hero(*unit);
    for (const auto &unit : w.units)
        if (IsElephant(unit.platform) || EffectiveMonsterKind(unit) != MonsterKind::None)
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
    for (const auto spell : spells) {
        const auto spec = CastingSpec(spell, 0.f, cast.circle);
        const auto *book = FindBookSpell(spell);
        if (grave_attack && (!book || (spec.target != SpellTarget::Enemy && spec.target != SpellTarget::HeroEnemy) ||
                             book->action == BookAction::TakeMana))
            continue;
        const int cost = CastManaCost(w, caster, spec);
        if (!can_cast(spell, cost))
            continue;
        const auto consider = [&](RegimentId regiment, UnitId unit, Vec3 point, uint32_t segment, float ground_value) {
            const auto *formation = FindRegiment(w, regiment);
            const bool cast_on_rank = power_ring && formation && !unit && IsFireAttack(spell);
            const float distance = Distance(origin, point);
            const bool ranged_demon = spell == demon && independent_demon;
            if (spell == SpellKind::BookWolfBlizzard) {
                if (!in_blizzard_range(point))
                    return;
            } else if (ranged_demon ? distance > demon_range :
                       ((!local(point) && !(cast_on_rank && regiment_in_contact(*formation))) ||
                        (!power_ring && spec.target != SpellTarget::FallenAlly && distance > spec.range_m)))
                return;
            // A deployed circle becomes a demon priority once fighting reaches it.
            // Independent commanders and other targets retain the book's boosted range.
            if (spell == demon && regiment && w.tick < demon_opening_ticks) {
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
                utility = MagicAiTargetValue(w, caster, spec, book, formation,
                                             FindUnit(w, unit), threats, command, origin, power_ring);
            if (utility <= 0.f)
                return;
            const float distance_weight = grave_attack ? .02f : .07f;
            utility -= .7f * float(cost) + .5f * float(spec.upkeep) + distance_weight * distance;
            if (grave_attack)
                utility = std::max(.01f, utility);
            if (utility <= best_value || MagicAlreadyPlanned(w, command))
                return;
            if (!CanTargetSpell(w, command)) {
                if (!ranged_demon || !demon_base.minimum_range_mana)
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
            if (HeroTarget(spec.target) || spec.target == SpellTarget::Any ||
                spell == SpellKind::BookThunderLightning || spell == demon ||
                (grave_attack && book->action == BookAction::SingleHit))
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
