bool TimePlacementClear(const World &w, Vec3 position, RegimentId formation, float clearance) {
    if (const auto &field = w.scenario.field_bounds;
        field && (std::abs(position.x) >= field->half_width_m || std::abs(position.y) >= field->half_height_m))
        return false;
    if (std::ranges::any_of(w.scenario.obstacles, [&](const Obstacle &area) {
        return TerrainBlocksMovement(area) && position.x >= area.min_x && position.x <= area.max_x &&
               position.y >= area.min_y && position.y <= area.max_y;
    }))
        return false;
    return std::ranges::none_of(w.units, [&](const UnitState &unit) {
        return unit.alive && (!formation || unit.regiment != formation) &&
               !IsInTimeCorridor(w, unit.regiment) &&
               std::hypot(unit.pose.position.x - position.x, unit.pose.position.y - position.y) < clearance;
    });
}

std::optional<Vec3> TimeReentryPoint(const World &w, Vec3 origin, RegimentId formation) {
    const auto *regiment = FindRegiment(w, formation);
    const auto can_fit = [&](Vec3 center, float clearance) {
        if (!regiment)
            return TimePlacementClear(w, center, {}, clearance);
        const auto displacement = center - origin;
        return std::ranges::all_of(regiment->units, [&](UnitId id) {
            const auto *member = FindUnit(w, id);
            return TimePlacementClear(w, member->pose.position + displacement, formation, clearance) &&
                   TimePlacementClear(w, member->slot.position + displacement, formation, clearance);
        });
    };
    if (can_fit(origin, 1.f))
        return origin;
    constexpr float clearance = 6.f * TimeStepM;
    // Search nearest rings in a fixed order so identical replays choose the same opening.
    constexpr int directions = 16;
    constexpr int search_rings = 16;
    for (int ring = 0; ring < search_rings; ++ring)
        for (int direction = 0; direction < directions; ++direction) {
            const auto offset = Forward(float(direction) * (2.f * Pi / directions)) *
                                (clearance + TimeStepM * float(ring));
            const auto point = origin + offset;
            if (can_fit(point, clearance))
                return point;
        }
    return std::nullopt;
}

void UpdateTimeCorridors(World &w) {
    for (auto effect = w.magic_effects.begin(); effect != w.magic_effects.end();) {
        if (effect->spell != SpellKind::BookTimeCorridor || effect->expires_tick > w.tick + 1) {
            ++effect;
            continue;
        }
        auto *regiment = FindRegiment(w, effect->target);
        if (!regiment || regiment->units.empty()) {
            effect = w.magic_effects.erase(effect);
            continue;
        }
        const auto position = TimeReentryPoint(w, effect->location, effect->target);
        if (!position) {
            ++effect;
            continue;
        }
        if (*position != regiment->pose.position)
            ShiftRegiment(w, *regiment, *position - regiment->pose.position);
        regiment->pose.yaw = effect->time_yaw;
        // The next returning regiment sees the renewed footprint immediately.
        effect = w.magic_effects.erase(effect);
    }
}

MagicEffectState &CreateTimeEffect(World &w, const MagicCastState &cast, Tick expiry = 0) {
    const auto key = std::tuple{cast.target, cast.spell, cast.selected_unit, cast.caster};
    auto position = std::ranges::lower_bound(w.magic_effects, key, {}, [](const MagicEffectState &effect) {
        return std::tuple{effect.target, effect.spell, effect.unit, effect.caster};
    });
    if (position == w.magic_effects.end() ||
        std::tuple{position->target, position->spell, position->unit, position->caster} != key) {
        MagicEffectState effect{cast.caster, cast.target, cast.spell};
        effect.unit = cast.selected_unit;
        position = w.magic_effects.insert(position, effect);
    }
    position->expires_tick = expiry;
    position->power_bonus = cast.power_bonus;
    return *position;
}

UnitId ResolveTimeCast(World &w, MagicCastState &cast, const BookSpellSpec &book) {
    auto *regiment = FindRegiment(w, cast.target);
    auto *figure = FindUnit(w, cast.selected_unit);
    const Tick now = w.tick + 1;
    const Tick cycle = MagicCycleTicks(w);
    const auto affected = figure ? figure->id :
        regiment && !regiment->units.empty() ? regiment->units.front() : UnitId{};
    if (book.check == BookCheck::Resistance) {
        const auto *resister = figure ? figure : regiment ? MostResistant(w, *regiment) : nullptr;
        if (resister && !ApplyResistanceRoll(w, cast, *resister))
            return affected;
    }
    cast.last_succeeded = true;
    switch (cast.spell) {
    case SpellKind::BookTimeLoop: {
        const auto option = cast.time_option == SpellOption::Default ? SpellOption::TimeLoopMelee : cast.time_option;
        const int phase = 1 << uint8_t(option);
        const bool duplicate = std::ranges::any_of(w.magic_effects, [&](const MagicEffectState &effect) {
            return effect.spell == cast.spell && effect.target == cast.target && effect.unit == cast.selected_unit &&
                   (effect.result & phase);
        });
        if (duplicate) {
            cast.last_succeeded = false;
            break;
        }
        CreateTimeEffect(w, cast, now + cycle).result |= phase;
        const auto repeat_action = [&](UnitState &unit) {
            if (option == SpellOption::TimeLoopRanged) {
                if (unit.ranged_attack)
                    unit.ranged_ready_tick = now;
                else if (unit.archer)
                    unit.ready_tick = now;
            }
            if (option == SpellOption::TimeLoopMelee) {
                if (unit.archer)
                    unit.dagger_ready_tick = now;
                else
                    unit.ready_tick = now;
            }
        };
        if (figure)
            repeat_action(*figure);
        else if (regiment)
            for (auto id : regiment->units)
                repeat_action(*FindUnit(w, id));
        break;
    }
    case SpellKind::BookTimeStasis: {
        auto &effect = CreateTimeEffect(w, cast, now + cycle);
        effect.location = cast.location;
        effect.time_yaw = cast.time_yaw;
        effect.time_length_m = cast.time_length_m;
        effect.time_width_m = cast.time_width_m;
        break;
    }
    case SpellKind::BookTimeGhostArrows:
        CreateTimeEffect(w, cast);
        break;
    case SpellKind::BookTimeSlow: {
        auto &effect = CreateTimeEffect(w, cast, now + cycle);
        ++effect.result;
        break;
    }
    case SpellKind::BookTimeWinds:
        CreateTimeEffect(w, cast).result |= cast.time_option == SpellOption::TimeWindsRanged ? 2 : 1;
        break;
    case SpellKind::BookTimeReturn: {
        const auto position = figure ? TimeReentryPoint(w, figure->pose.position, {}) : std::nullopt;
        if (!position) {
            cast.last_succeeded = false;
            break;
        }
        const Pose death_pose = figure->pose;
        const auto spent_crystals = CasterSchool(w, figure->id) == MagicSchool::Time ?
            figure->magic_mana_adjustment : 0;
        const auto former_circle = DissolvedMagicCircleOrigin(w, *figure);
        // Restore the last wound and reserve the original ID. Formation movement can bring
        // a restored officer to its slot on later ticks.
        if (regiment && !former_circle)
            ApplyRaise(w, *regiment, *figure);
        else {
            const UnitSpec original = *OriginalUnit(w, figure->id);
            const auto ammunition = figure->ammunition_remaining;
            *figure = {};
            static_cast<UnitSpec &>(*figure) = original;
            figure->ammunition_remaining = ammunition;
            if (former_circle) {
                figure->regiment = {};
                figure->independent_team = FindRegiment(w, former_circle)->team;
            }
        }
        figure->health = std::min(1.f, figure->health);
        figure->pose = {*position, death_pose.yaw};
        if (figure->time_skiff)
            figure->pose.position.z = FlightHeight(FlightAltitude::Low);
        if (figure->dragon_body_wound_limit && regiment) {
            // The lone dragon's regiment still has its last flight pose after the fall.
            regiment->pose = regiment->slots.front() = figure->slot = figure->pose;
            regiment->flight_altitude = FlightAltitude::Ground;
            regiment->manual_flight_control = false;
            regiment->route.clear();
            regiment->waypoint = 0;
            regiment->march_lane.reset();
            regiment->decision_tick = regiment->decision_until = 0;
        } else if (!figure->regiment) {
            figure->slot = figure->pose;
        }
        figure->ready_tick = now;
        figure->ranged_ready_tick = figure->ranged_attack ? now : 0;
        figure->magic_mana_adjustment = spent_crystals;
        if (former_circle) {
            DebitStableMana(w, *figure, {}, PersonalStableMana(w, *figure, now), now);
            if (CasterSchool(w, figure->id) == MagicSchool::Grave)
                figure->soul_lantern_spent_cycle = ManaCycle(w, now);
        }
        figure->time_returned = true;
        break;
    }
    case SpellKind::BookTimeCorridor: {
        const Tick next_cycle = now + cycle - (now % cycle);
        auto &effect = CreateTimeEffect(w, cast, next_cycle);
        effect.location = regiment->pose.position;
        effect.time_yaw = regiment->pose.yaw;
        break;
    }
    default:
        cast.last_succeeded = false;
        break;
    }
    return affected;
}
