#include "Fortress.h"
#include "battle/FortressSiege.h"

namespace battle {
bool WallPostProfileMatches(const UnitSpec &replacement, const UnitSpec &original) {
    return replacement.platform == original.platform && replacement.troop == original.troop &&
        replacement.archer == original.archer && replacement.ranged_weapon == original.ranged_weapon &&
        replacement.ranged_attack.has_value() == original.ranged_attack.has_value();
}

unsigned ReinforceWall(World &world, RegimentId reserve_id, unsigned limit) {
    auto *reserve = FindRegiment(world, reserve_id);
    if (!reserve || reserve->wall_detachment || reserve->panic)
        return 0;
    const auto inside_courtyard = [&](Vec3 point) {
        if (!world.scenario.fortress)
            return true;
        const auto &fort = *world.scenario.fortress;
        const auto local = point - fort.center;
        return std::abs(local.x) < fort.half_width - fort.wall_half_thickness &&
               std::abs(local.y) < fort.half_height - fort.wall_half_thickness &&
               std::abs(local.z) <= .1f;
    };
    if (!inside_courtyard(reserve->pose.position))
        return 0;
    std::vector<UnitState *> candidates;
    for (const auto id : reserve->units) {
        auto *unit = FindUnit(world, id);
        if (unit && unit->alive && unit->platform == BattlePlatform::None &&
            unit->control == ControlMode::FormationControlled &&
            inside_courtyard(unit->pose.position) && !unit->skirmisher && !unit->skirmisher_returning &&
            std::ranges::none_of(world.officers, [id](const OfficerSpec &officer) { return officer.unit == id; }))
            candidates.push_back(unit);
    }

    unsigned assigned = 0;
    for (auto &wall : world.regiments) {
        if (assigned >= limit)
            break;
        if (!wall.wall_detachment || wall.team != reserve->team || wall.units.size() == wall.slots.size())
            continue;
        std::vector<bool> occupied(wall.slots.size());
        for (const auto id : wall.units)
            occupied[FindUnit(world, id)->slot_index] = true;
        size_t slot_index = 0;
        for (const auto &original : world.scenario.units) {
            if (assigned >= limit)
                break;
            if (original.regiment != wall.id)
                continue;
            const auto post = slot_index++;
            if (occupied[post])
                continue;
            const Pose destination = wall.slots[post];
            const auto segment = SiegeSegmentAt(world, destination.position);
            if (SiegeWallSectionCollapsed(world, segment))
                continue;
            auto chosen = candidates.end();
            float nearest = WallReinforcementRadiusM * WallReinforcementRadiusM;
            for (auto candidate = candidates.begin(); candidate != candidates.end(); ++candidate) {
                if (!WallPostProfileMatches(**candidate, original))
                    continue;
                auto delta = (*candidate)->pose.position - destination.position;
                delta.z = 0.f;
                const float squared = Dot(delta, delta);
                if (squared <= nearest && (chosen == candidates.end() || squared < nearest ||
                    (*candidate)->id < (*chosen)->id)) {
                    nearest = squared;
                    chosen = candidate;
                }
            }
            if (chosen == candidates.end())
                continue;
            auto &unit = **chosen;
            candidates.erase(chosen);
            unit.regiment = wall.id;
            unit.pose = unit.slot = destination;
            unit.slot_index = uint32_t(post);
            unit.attack_target = {};
            unit.desired_velocity = unit.contact_travel = {};
            unit.skirmisher = unit.skirmisher_returning = unit.dagger_drawn = unit.bypassing = false;
            unit.melee_bypass_retry_tick = 0;
            unit.melee_bypass_side = 0;
            wall.units.insert(std::ranges::lower_bound(wall.units, unit.id), unit.id);
            std::erase(reserve->units, unit.id);
            ++assigned;
        }
    }
    reserve->initial_count -= assigned;
    reserve->discipline_window_count -= std::min<uint64_t>(reserve->discipline_window_count, assigned);
    reserve->panic_loss_count = std::min(reserve->panic_loss_count, reserve->initial_count);
    if (reserve->units.empty())
        reserve->ranged_gap_since = 0;
    return assigned;
}

void ReplenishFortressDefenders(World &world, const std::set<RegimentId> &player_regiments) {
    if (!world.scenario.fortress || world.siege_segments.empty())
        return;
    const int32_t team = world.scenario.fortress->defending_team;
    constexpr Tick Cadence = 36;
    for (const auto &reserve : world.regiments) {
        if (reserve.team != team || player_regiments.contains(reserve.id) ||
            reserve.wall_detachment || reserve.units.size() < 4 ||
            reserve.panic || reserve.melee_engaged || reserve.following_officer ||
            (reserve.order && (reserve.order->player_direct || reserve.order->priority >= PlayerOrderPriority)) ||
            world.tick % Cadence != reserve.id.value % Cadence)
            continue;
        if (ReinforceWall(world, reserve.id, 1))
            world.events.push_back({{world.next_event_id++}, world.tick, EventKind::OrderChanged,
                                    {}, {}, reserve.id, 1.f, "wall detachment reinforced"});
    }
}
} // namespace battle
