constexpr float EffectiveCastRangeBonus(const MagicCastState &cast) {
    return cast.range_bonus_m - (cast.time_rift ? TimeRiftRangePenaltyM : 0.f);
}

bool ValidTimeOption(SpellKind spell, SpellOption option) {
    switch (option) {
    case SpellOption::Default: return true;
    case SpellOption::TimeLoopMove: case SpellOption::TimeLoopRanged: case SpellOption::TimeLoopMelee:
        return spell == SpellKind::BookTimeLoop;
    case SpellOption::TimeWindsRanged: return spell == SpellKind::BookTimeWinds;
    }
    return false;
}

auto FindPendingTimeRift(auto &world, UnitId target) {
    return std::ranges::find_if(world.magic_casts, [&](const MagicCastState &cast) {
        return cast.caster == target && cast.due_tick > world.tick && !cast.time_rift;
    });
}

Vec3 StasisLocal(Vec3 center, float yaw, Vec3 point) {
    const auto offset = point - center;
    return {Dot(offset, Forward(yaw)), Dot(offset, Right(yaw)), 0.f};
}

Obstacle StasisBounds(float length, float width) {
    return {-length / 2.f, -width / 2.f, length / 2.f, width / 2.f, true};
}

bool FightingInStasisArea(const World &w, const UnitState &unit) {
    if (const auto *group = FindRegiment(w, unit.regiment); group && group->melee_engaged)
        return true;
    if (const auto *target = FindUnit(w, unit.attack_target);
        target && target->alive && UnitTeam(w, *target) != UnitTeam(w, unit) &&
        Distance(unit.pose.position, target->pose.position) <= unit.weapon.range)
        return true;
    return std::ranges::any_of(w.attacks, [&](const PendingAttack &attack) {
        return !attack.projectile && (attack.source == unit.id || attack.target == unit.id);
    });
}

bool InsideStasis(Vec3 center, float yaw, float length, float width, Vec3 point) {
    const auto local = StasisLocal(center, yaw, point);
    return std::abs(local.x) <= length / 2.f && std::abs(local.y) <= width / 2.f;
}
