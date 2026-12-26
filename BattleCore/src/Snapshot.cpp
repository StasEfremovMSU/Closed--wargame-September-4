#include "battle/Snapshot.h"
#include "PersonalCombatRules.h"
#include "Heroism.h"
#include "OfficerOrderRules.h"
#include "OrderArbitration.h"
#include "RegimentStandardRules.h"
#include "battle/Control.h"
#include "battle/MagicCircle.h"
#include "ArmyStaff.h"
#include "Fortress.h"
#include "MagicRules.h"
#include "battle/FortressSiege.h"
#include "battle/FortressEquipment.h"
#include "battle/command/Services.h"
#include <bit>
#include <map>
#include <set>
#include <tuple>
namespace battle {
Snapshot Capture(const World &w) {
    return {w.scenario.rules.tactical_command ? 4u : 3u, w};
}
Result<World> Restore(const Snapshot &s) {
    auto bad = [](std::string message) {
        return Result<World>{Status::InvalidInput, {}, {{"snapshot", 0, std::move(message)}}};
    };
    if (s.schema_version < 2 || s.schema_version > 4)
        return bad("unsupported snapshot version");
    if (s.state.scenario.rules.tactical_command != (s.schema_version == 4))
        return bad("snapshot version does not match the tactical command rules");
    if (s.schema_version == 2 &&
        (s.state.command_state || s.state.scenario.command_setup ||
         std::any_of(s.state.commands.begin(), s.state.commands.end(), [](const auto &e) {
             return e.command.kind == CommandKind::IssueCommandTask;
         })))
        return bad("version 2 snapshots cannot contain command hierarchy state");
    if (s.schema_version == 2 && (!s.state.regiment_standards.empty() ||
        std::ranges::any_of(s.state.commands, [](const auto &e) {
            return e.command.kind == CommandKind::PickUpStandard;
        })))
        return bad("version 2 snapshots cannot contain regimental standard state");
    auto valid = ValidateScenario(s.state.scenario);
    if (!valid)
        return {valid.status, {}, valid.diagnostics};
    World w = s.state;
    w.scenario = std::move(valid.value);
    const auto valid_revision = [&](command::IssueRevision revision) {
        return w.scenario.rules.tactical_command && revision.sequence && revision.tick <= w.tick &&
            std::ranges::binary_search(w.accepted_sequences, revision.sequence);
    };
    const auto valid_player_order = [&](const Order &order) {
        return !order.player_revision || (order.player_direct && valid_revision(*order.player_revision) &&
            std::ranges::find(w.officers, order.issuer, &OfficerSpec::id) != w.officers.end());
    };
    if (w.scenario.command_setup && std::ranges::any_of(w.scenario.command_setup->missions, [](const auto &task) {
            return task.player_revision.has_value() || bool(task.addressed_regiment);
        }))
        return bad("initial mission contains player authority");
    if (w.siege_segments.size() != w.scenario.siege_segments.size())
        return bad("siege segment state does not match the scenario");
    for (size_t i = 0; i < w.siege_segments.size(); ++i) {
        const auto &spec = w.scenario.siege_segments[i];
        const auto max_hits = spec.kind == SiegeSegmentKind::Gate ? SiegeGateHits : SiegeWallHits;
        const auto hits = w.siege_segments[i].remaining_hits;
        if (hits > max_hits || std::ranges::count(w.scenario.obstacles, spec.bounds) != (hits ? 1 : 0))
            return bad("siege segment geometry does not match its damage");
        const auto capture = w.siege_segments[i].gate_capture_ticks;
        if (capture) {
            const bool captured = IsCapturedFortressGate(w.siege_segments[i]) && w.scenario.fortress &&
                w.scenario.fortress->castle_town;
            if ((!captured && (!hits || capture >= FortressGateCaptureTicks)) ||
                !FortressGatehouseRoof(w, uint32_t(i + 1)))
                return bad("invalid gatehouse capture progress");
        }
    }
    std::sort(w.units.begin(), w.units.end(), [](auto &a, auto &b) { return a.id < b.id; });
    std::sort(w.regiments.begin(), w.regiments.end(), [](auto &a, auto &b) { return a.id < b.id; });
    std::set<std::pair<uint32_t, UnitId>> gate_blockers;
    const auto sample_tick = w.tick + 1;
    for (const auto &jam : w.gate_jams) {
        if (!IsDestroyedFortressGate(w, jam.segment) || !FindUnit(w, jam.unit) || !FindRegiment(w, jam.waiting) ||
            !gate_blockers.emplace(jam.segment, jam.unit).second || !Finite(jam.position) ||
            !Finite(jam.entry) || !Finite(jam.exit) || jam.entry.z != 0.f || jam.exit.z != 0.f ||
            Distance(jam.entry, jam.exit) < .1f || !jam.stalled_since || jam.stalled_since > jam.observed_tick ||
            jam.observed_tick > sample_tick || (jam.marked_tick && (jam.marked_tick < jam.stalled_since ||
            jam.marked_tick > sample_tick)) || (jam.cleared_tick && (!jam.marked_tick ||
            jam.cleared_tick < jam.marked_tick || jam.cleared_tick > sample_tick)))
            return bad("invalid gate blockage observation");
    }
    if (!ValidateFortressClimbs(w))
        return bad("invalid fortress climb observation");
    if (!ValidateFortressEquipment(w))
        return bad("invalid siege equipment state");
    if (w.units.size() != w.scenario.units.size() ||
        w.regiments.size() != w.scenario.regiments.size() ||
        w.officers.size() < w.scenario.officers.size())
        return bad("snapshot roster differs from scenario");
    auto canonical = [](auto &a, auto &b) { return a.id < b.id; };
    std::sort(w.scenario.regiments.begin(), w.scenario.regiments.end(), canonical);
    std::sort(w.scenario.officers.begin(), w.scenario.officers.end(), canonical);
    std::sort(w.officers.begin(), w.officers.end(), canonical);
    if (!std::equal(w.scenario.officers.begin(), w.scenario.officers.end(), w.officers.begin()))
        return bad("officer definitions differ from scenario");
    std::sort(w.scenario.units.begin(), w.scenario.units.end(), canonical);
    std::sort(w.magic_casts.begin(), w.magic_casts.end(), [](const auto &a, const auto &b) { return a.caster < b.caster; });
    UnitId previous_caster{};
    for (const auto &cast : w.magic_casts) {
        const auto *spell = FindSpellSpec(cast.spell);
        const bool position_target = spell && (spell->target == SpellTarget::Self || spell->target == SpellTarget::Ground ||
                                               spell->target == SpellTarget::Structure ||
                                               (cast.spell == SpellKind::NatureBear && cast.circle == SpellCircle::Power));
        const bool raise = spell && spell->target == SpellTarget::FallenAlly;
        const bool invalid_due_tick = WingedDemonInFlight(cast, w.tick)
            ? w.tick - cast.due_tick >= WingedDemonContactDelayTicks || !cast.selected_unit
            : cast.due_tick <= w.tick || cast.due_tick - w.tick >= MagicWindupTicks;
        if (!cast.caster || cast.caster == previous_caster || !spell ||
            (cast.automatic && (!w.scenario.rules.automatic_magic || !cast.due_tick)) ||
            (cast.target ? !FindRegiment(w, cast.target) : !position_target && !cast.selected_unit) ||
            (cast.selected_unit && !FindUnit(w, cast.selected_unit)) || !Finite(cast.location) ||
            cast.circle > SpellCircle::Death || !Finite(cast.circle_origin) ||
            (cast.circle != SpellCircle::Power && cast.circle_origin != Vec3{}) ||
            cast.power_bonus < 0 || cast.power_bonus > StableManaCap * 2 ||
            cast.time_option > SpellOption::TimeWindsRanged || !std::isfinite(cast.time_yaw) ||
            !std::isfinite(cast.time_length_m) || !std::isfinite(cast.time_width_m) ||
            (cast.spell == SpellKind::BookTimeStasis
                 ? cast.time_length_m < 12.f || cast.time_length_m > 192.f ||
                   cast.time_width_m < 6.f || cast.time_width_m > 66.f
                 : cast.time_length_m != 0.f || cast.time_width_m != 0.f || cast.time_yaw != 0.f) ||
            !std::isfinite(cast.range_bonus_m) || cast.range_bonus_m < 0.f ||
            cast.range_bonus_m > float(StableManaCap) * 10.f ||
            cast.siege_segment > w.siege_segments.size() || (cast.last_die != 20 && cast.last_die != 6) ||
            !HasSpellSchool(w, cast.caster, cast.spell) || !cast.ready_tick ||
            (cast.due_tick && (invalid_due_tick ||
                              cast.ready_tick <= cast.due_tick || cast.ready_tick - cast.due_tick != MagicRecoveryTicks)) ||
            cast.last_roll < 0 || cast.last_roll > cast.last_die || cast.last_threshold < 0 || cast.last_threshold > 20 ||
            (!cast.last_roll && (cast.last_roll_is_resistance || cast.last_threshold)) ||
            ((cast.due_tick && raise) != bool(cast.fallen_unit)) ||
            (cast.fallen_unit && (!FindUnit(w, cast.fallen_unit) ||
                                  !FindUnit(w, cast.fallen_unit)->raiseable_skeleton ||
                                  FindUnit(w, cast.fallen_unit)->regiment != cast.target)))
            return bad("invalid magic cast state");
        previous_caster = cast.caster;
    }
    const auto effect_key = [](const MagicEffectState &effect) {
        return std::tuple{effect.target, effect.spell, effect.unit, effect.caster};
    };
    if (!std::ranges::is_sorted(w.magic_effects, {}, effect_key) ||
        std::ranges::adjacent_find(w.magic_effects, {}, effect_key) != w.magic_effects.end())
        return bad("duplicate or unordered magic effects");
    for (const auto &effect : w.magic_effects) {
        const auto *caster = FindUnit(w, effect.caster);
        const auto *target = FindRegiment(w, effect.target);
        const auto *book = FindBookSpell(effect.spell);
        const bool old_spell = effect.spell <= SpellKind::NatureBear;
        const auto *spell = FindSpellSpec(effect.spell);
        if (!caster || !spell || !IsMaintainedSpell(effect.spell) || !Finite(effect.location) ||
            effect.power_bonus < 0 || effect.power_bonus > StableManaCap * 2 || effect.circle > SpellCircle::Death ||
            (effect.target && !target) || (effect.unit && !FindUnit(w, effect.unit)) ||
            (effect.expires_tick && effect.expires_tick <= w.tick && effect.spell != SpellKind::BookTimeCorridor) ||
            (effect.next_upkeep_tick && (effect.next_upkeep_tick <= w.tick || !spell->upkeep ||
                                        spell->school == MagicSchool::Time ||
                                        effect.next_upkeep_tick % MagicCycleTicks(w) != 0)) ||
            !std::isfinite(effect.time_yaw) ||
            !std::isfinite(effect.time_length_m) || !std::isfinite(effect.time_width_m) ||
            (effect.spell == SpellKind::BookTimeStasis
                 ? effect.time_length_m < 12.f || effect.time_length_m > 192.f ||
                   effect.time_width_m < 6.f || effect.time_width_m > 66.f
                 : effect.time_length_m != 0.f || effect.time_width_m != 0.f ||
                   (effect.spell != SpellKind::BookTimeCorridor && effect.time_yaw != 0.f)) ||
            !HasSpellSchool(w, effect.caster, effect.spell) ||
            (old_spell && !effect.unit &&
             (effect.spell != SpellKind::NatureBear || effect.circle != SpellCircle::Power) &&
             (!target || (UnitTeam(w, *caster) != target->team) != (spell->target == SpellTarget::Enemy))) ||
            (!old_spell && !book))
            return bad("invalid magic effect");
    }
    std::map<UnitId, const RegimentState *> recruited;
    for (size_t i = w.scenario.officers.size(); i < w.officers.size(); ++i) {
        const auto &officer = w.officers[i];
        if (!w.command_state || !w.scenario.command_setup ||
            officer != OfficerSpec{officer.id, officer.unit, command::ArmyStaffOfficerRole})
            return bad("invalid recruited officer definition");
        const auto &hierarchy = w.command_state->hierarchy;
        const auto staff = std::ranges::find(hierarchy.support, officer.id, &command::SupportAssignment::officer);
        const auto *army = staff != hierarchy.support.end() && staff->duty == command::SupportDuty::Adjutant
            ? command::FindNode(hierarchy, staff->command) : nullptr;
        const auto original = std::ranges::lower_bound(w.scenario.units, officer.unit, {}, &UnitSpec::id);
        const auto *source = original != w.scenario.units.end() && original->id == officer.unit &&
                original->troop == UnitTroop::Mounted && original->platform == BattlePlatform::None
            ? FindRegiment(w, original->regiment) : nullptr;
        if (!army || army->level != command::Level::Army || !source || source->team != army->team)
            return bad("recruited adjutant did not come from friendly cavalry");
        const auto owned = command::OwnedRegiments(hierarchy, army->id);
        if (std::ranges::find(owned, source->id) == owned.end() || !recruited.emplace(officer.unit, source).second)
            return bad("invalid or duplicate army staff transfer");
    }
    std::map<uint64_t, uint64_t> original_counts;
    std::map<RegimentId, std::vector<const UnitSpec *>> wall_posts;
    for (const auto &unit : w.scenario.units) {
        const auto *initial_regiment = FindRegiment(w, unit.regiment);
        const auto *actual = FindUnit(w, unit.id);
        const auto *current_regiment = actual ? FindRegiment(w, actual->regiment) : nullptr;
        if (initial_regiment && initial_regiment->wall_detachment)
            wall_posts[unit.regiment].push_back(&unit);
        if (!recruited.contains(unit.id) && (!current_regiment || !current_regiment->wall_detachment ||
                                            current_regiment == initial_regiment))
            ++original_counts[unit.regiment.value];
    }
    for (size_t i = 0; i < w.regiments.size(); ++i) {
        const auto &initial = w.scenario.regiments[i];
        RegimentSpec definition = w.regiments[i];
        definition.pose = initial.pose;
        definition.formation = initial.formation;
        if (definition != initial ||
            w.regiments[i].initial_count != original_counts[initial.id.value])
            return bad("regiment definitions differ from scenario");
    }
    Scenario runtime = w.scenario;
    runtime.units.clear();
    runtime.regiments.clear();
    runtime.officers = w.officers;
    if (!recruited.empty())
        runtime.command_setup->hierarchy.support = w.command_state->hierarchy.support;
    const Tick magic_cycle = w.tick / MagicCycleTicks(w) + 1;
    std::optional<World> unbroken_fortress;
    const auto reachable_before_collapse = [&](Vec3 home, Vec3 point) {
        if (!unbroken_fortress) {
            auto &original = unbroken_fortress.emplace();
            original.scenario.fortress = w.scenario.fortress;
            original.scenario.obstacles = w.scenario.obstacles;
            original.scenario.siege_segments = w.scenario.siege_segments;
            original.siege_segments = w.siege_segments;
            for (size_t i = 0; i < original.siege_segments.size(); ++i)
                if (SiegeWallSectionCollapsed(w, uint32_t(i + 1)))
                    original.siege_segments[i].remaining_hits = 1;
        }
        return CanReachDaykanReliefPost(*unbroken_fortress, home, point);
    };
    for (auto &u : w.units) {
        auto initial = std::lower_bound(w.scenario.units.begin(), w.scenario.units.end(), u.id,
                                        [](auto &v, UnitId id) { return v.id < id; });
        const auto officer = std::ranges::find(w.officers, u.id, &OfficerSpec::unit);
        const bool time_mage = officer != w.officers.end() && officer->magic_school == MagicSchool::Time;
        const int64_t mana_floor = time_mage ? -int64_t(officer->time_mana_crystals) :
                                   -int64_t(w.tick / MagicCycleTicks(w)) - 3;
        const auto mana_ceiling = time_mage ? 0 : INT32_MAX;
        if (initial == w.scenario.units.end() || initial->id != u.id || u.monster_kind != initial->monster_kind ||
            u.bansrot != initial->bansrot || u.royal_heavy_knight != initial->royal_heavy_knight || !std::isfinite(u.health) ||
            (u.fallen_magic_tick && (u.alive || !u.raiseable_skeleton || u.fallen_magic_tick > w.tick)) ||
            u.magic_mana_adjustment < (u.shaman_mana_spent_cycle ? -ShamanManaPerCycle : mana_floor) ||
            u.magic_mana_adjustment > mana_ceiling ||
            (u.magic_mana_adjustment && std::ranges::none_of(w.officers, [&](const auto &officer) {
                return officer.unit == u.id && officer.magic_school != MagicSchool::None &&
                       officer.magic_school != MagicSchool::Crown;
            })) ||
            (u.shaman_mana_spent_cycle && (u.shaman_mana_spent_cycle > magic_cycle ||
                u.magic_mana_adjustment >= 0 || std::ranges::none_of(w.officers, [&](const auto &officer) {
                    return officer.unit == u.id && IsShamanSchool(officer.magic_school);
                }))) ||
            u.soul_lantern_spent_cycle > magic_cycle ||
            (u.soul_lantern_spent_cycle && std::ranges::none_of(w.officers, [&](const auto &officer) {
                return officer.unit == u.id && officer.magic_school == MagicSchool::Grave;
            })) ||
            u.health < 0 || u.health > initial->health || u.alive != (u.health > 0) ||
            uint8_t(u.control) > uint8_t(ControlMode::Dead) ||
            ((u.control == ControlMode::Dead) == u.alive) || !Finite(u.pose) || !Finite(u.slot) ||
            !Finite(u.desired_velocity) || !Finite(u.contact_travel) ||
            u.melee_bypass_side < -1 || u.melee_bypass_side > 1 ||
            (u.rear_rank_march && (!u.alive || u.control != ControlMode::PlayerControlled ||
                                  u.id != w.controlled || Length(u.desired_velocity) <= .01f)) ||
            (u.rout_waypoint && !w.scenario.rules.individual_rout) ||
            !std::isfinite(u.jump_base_z) || !std::isfinite(u.parry_yaw) ||
            u.jump_started_tick > w.tick || (!u.jump_started_tick && u.jump_base_z != 0.f) ||
            (u.parry_until && (u.parry_until <= w.tick || u.parry_until > u.parry_ready_tick)) ||
            (!u.parry_until && u.parry_yaw != 0.f) || (u.parry_until && u.jump_started_tick) ||
            ((u.jump_started_tick || u.parry_until) && u.control != ControlMode::PlayerControlled) ||
            ((u.jump_started_tick || u.parry_ready_tick) && u.platform != BattlePlatform::None) ||
            (u.parry_ready_tick && !u.alive) ||
            (u.ranged_ready_tick && !u.ranged_attack) ||
            (u.kneeling_fire_tick && !((w.scenario.rules.linear_infantry && u.archer &&
                u.ranged_weapon == RangedWeapon::Musket && u.troop != UnitTroop::Mounted &&
                u.platform == BattlePlatform::None) ||
                (u.platform == BattlePlatform::Catapult && FindRegiment(w, u.regiment) &&
                 FindRegiment(w, u.regiment)->autonomous_single_figure))) ||
            (u.field_gun_deploy_until && u.field_gun_class != FieldGunClass::Light) ||
            ((u.dagger_drawn || u.skirmisher || u.skirmisher_returning) && (!u.archer || !u.alive)) ||
            (u.skirmisher && u.skirmisher_returning))
            return bad("invalid runtime unit");
        if (const auto &personal = u.personal_combat; personal != PersonalCombatState{}) {
            const auto &queued = personal.queued_strike;
            const Tick perfect_until = personal.perfect_parry_until;
            // Tap snapshots keep the original four-tick gap. A held guard beyond that can only
            // carry protection up to the next tick boundary.
            const bool invalid_guard = perfect_until && (u.parry_until < 4 ||
                perfect_until > u.parry_until - 4 ||
                (perfect_until < u.parry_until - 4 && u.parry_until != w.tick + 1));
            const bool active = personal.charge_start || personal.perfect_parry_until || personal.counter_until > w.tick ||
                personal.dodge_until || personal.cry_until > w.tick || queued.result != PersonalCombatResult::None;
            if (!u.alive || personal.charge_start > w.tick + 1 ||
                (active && !EligibleForPersonalCombat(w, u)) ||
                invalid_guard ||
                (bool(personal.counter_target) != bool(personal.counter_until)) ||
                (personal.counter_target && !FindUnit(w, personal.counter_target)) ||
                !Finite(personal.dodge_direction) || personal.dodge_direction.z != 0.f ||
                (personal.dodge_until && (personal.dodge_until <= w.tick || personal.dodge_until > personal.dodge_ready_tick ||
                    std::abs(Length(personal.dodge_direction) - 1.f) > .0001f)) ||
                (!personal.dodge_until && personal.dodge_direction != Vec3{}) ||
                personal.cry_until > personal.cry_ready_tick || personal.heavy_recovery_until > personal.strike_ready_tick ||
                (queued.result != PersonalCombatResult::None &&
                    (!IsPersonalStrike(queued.result) || queued.side > PersonalCombatSide::Right ||
                     !std::isfinite(queued.aim_yaw) || std::abs(queued.aim_yaw) > Pi || personal.charge_start)) ||
                (queued.result == PersonalCombatResult::None && queued != PersonalStrikeIntent{}))
                return bad("invalid personal combat state");
        }
        if ((!u.time_skiff && u.time_skiff_climb_until) ||
            (u.time_skiff && u.alive && u.pose.position.z != FlightHeight(FlightAltitude::Low) &&
             u.pose.position.z != FlightHeight(FlightAltitude::High)))
            return bad("invalid flying skiff state");
        const auto &wounds = u.dragon_wounds;
        if ((!u.dragon_body_wound_limit && wounds != DragonWounds{}) ||
            wounds.head > 1 || wounds.torso > u.dragon_body_wound_limit || wounds.forelegs > 2 ||
            wounds.wings > 2 || wounds.tail > 1 || (u.alive && (wounds.head ||
            (u.dragon_body_wound_limit && wounds.torso >= u.dragon_body_wound_limit) ||
            (wounds.wings == 2 && u.pose.position.z > 0.f))))
            return bad("invalid dragon wounds");
        UnitSpec definition = u;
        definition.pose = initial->pose;
        definition.health = initial->health;
        UnitSpec expected = *initial;
        if (const auto staff = recruited.find(u.id); staff != recruited.end()) {
            expected.regiment = {};
            expected.independent_team = staff->second->team;
            expected.speed = command::RecruitedAdjutantSpeed(expected.speed);
        }
        if (const auto origin = DetachedMagicCircleOrigin(w, u)) {
            expected.regiment = {};
            expected.independent_team = FindRegiment(w, origin)->team;
        }
        const auto *wall = FindRegiment(w, u.regiment);
        bool grounded_wall_corpse = false, on_relief_route = false;
        if (wall && wall->wall_detachment) {
            const auto *origin = FindRegiment(w, initial->regiment);
            const auto &posts = wall_posts[wall->id];
            const auto segment = SiegeSegmentAt(w, u.slot.position);
            auto occupied = u.pose;
            const bool daykan_post = IsDaykanWallPost(w, u, wall);
            if (u.platform == BattlePlatform::Ballista || daykan_post)
                occupied.yaw = u.slot.yaw;
            if (!u.alive && SiegeWallSectionCollapsed(w, segment)) {
                auto landing = u.slot;
                landing.position.z = w.scenario.fortress->center.z;
                grounded_wall_corpse = occupied == landing || (daykan_post &&
                    occupied.position.z == landing.position.z && SiegeSegmentAt(w, occupied.position) == segment &&
                    Distance(occupied.position, landing.position) <= DaykanWallGuardRadiusM);
            }
            const bool at_post = occupied == u.slot || (daykan_post &&
                WithinDaykanWallPost(w, u.slot.position, occupied.position));
            if (!at_post && !grounded_wall_corpse && daykan_post && u.speed > 0.f && !u.time_skiff) {
                const auto home = u.slot.position;
                const auto point = occupied.position;
                const auto &fort = *w.scenario.fortress;
                // A section can collapse after the guard has left its post.
                // Check the route on the original walls and the position on the live deck.
                if (!u.alive && point.z == fort.center.z &&
                    SiegeWallSectionCollapsed(w, SiegeSegmentAt(w, point))) {
                    auto from_deck = point;
                    from_deck.z = fort.center.z + fort.walk_height;
                    grounded_wall_corpse = reachable_before_collapse(home, from_deck);
                } else {
                    on_relief_route = CanReachDaykanReliefPost(w, home, point) ||
                        (IsDaykanRampartPosition(w, point) && reachable_before_collapse(home, point));
                }
            }
            if (!origin || origin->team != wall->team || (origin->wall_detachment && origin != wall) ||
                u.slot_index >= posts.size() || u.slot != posts[u.slot_index]->pose ||
                (!at_post && !on_relief_route && !grounded_wall_corpse) ||
                (u.alive && (u.control != ControlMode::FormationControlled ||
                             (!on_relief_route && SiegeWallSectionCollapsed(w, segment)))) ||
                !WallPostProfileMatches(u, *posts[u.slot_index]) ||
                (origin == wall && initial->id != posts[u.slot_index]->id))
                return bad("invalid wall post assignment");
            expected.regiment = wall->id;
            if (w.scenario.fortress && !expected.ammunition && UsesFootBow(expected))
                expected.ammunition = DefaultFortressBowAmmunition;
            if (expected.ammunition == DefaultFortressBowAmmunition && !u.ammunition &&
                !u.ammunition_remaining && UsesFootBow(u)) {
                const auto legacy = std::ranges::find(s.state.scenario.units, u.id, &UnitSpec::id);
                if (legacy != s.state.scenario.units.end() && !legacy->ammunition)
                    u.ammunition = definition.ammunition = u.ammunition_remaining = expected.ammunition;
            }
        }
        if (definition != expected || u.ammunition_remaining > expected.ammunition)
            return bad("unit definitions differ from scenario");
        UnitSpec spec = u;
        if (u.time_skiff)
            spec.pose.position.z = initial->pose.position.z;
        if (!u.alive)
            spec.health = 1;
        if (grounded_wall_corpse || on_relief_route)
            spec.pose = u.slot;
        runtime.units.push_back(spec);
    }
    for (const auto &r : w.regiments)
        runtime.regiments.push_back(r);
    valid = ValidateScenario(std::move(runtime));
    if (!valid)
        return {valid.status, {}, valid.diagnostics};
    std::set<uint64_t> members;
    const auto normalized = [](float value) { return value >= 0.f && value <= 1.f; };
    for (const auto &r : w.regiments) {
        if (r.personal_order) {
            const auto &p = *r.personal_order;
            if (!valid_revision(p.revision) || !p.officer || !FindUnit(w, p.officer) ||
                std::ranges::find(w.officers, p.officer, &OfficerSpec::unit) == w.officers.end() ||
                p.completion > PersonalCompletion::Hold || p.end > PersonalOrderEnd::Dispersed ||
                !Finite(p.objective) || p.order.value >= w.next_order_id ||
                (!p.order && p.completion != PersonalCompletion::Follow))
                return bad("invalid personal order state");
        }
        if (r.initial_count < r.units.size() || r.waypoint > r.route.size() ||
            r.flight_altitude > FlightAltitude::High ||
            (!r.flight_capable && (r.flight_altitude != FlightAltitude::Ground || r.manual_flight_control)) ||
            (r.flight_capable && (r.pose.position.z < 0.f || r.pose.position.z > FlightHeight(FlightAltitude::High))) ||
            r.panic_loss_count > r.initial_count || r.last_damage_tick > w.tick ||
            r.last_hostile_shot_tick > w.tick || !std::isfinite(r.artillery_pressure) ||
            (r.ranged_gap_since && (r.ranged_gap_since > w.tick ||
             !w.scenario.rules.close_ranged_casualty_gaps || !w.scenario.rules.regiment_tactics ||
             r.units.empty() || r.units.size() >= r.slots.size())) ||
            (r.breach_rearm_tick && (!w.scenario.rules.regiment_tactics ||
                                   !w.scenario.rules.linear_infantry || !w.scenario.rules.local_melee)) ||
            r.artillery_pressure < 0.f || r.artillery_pressure > 1.f ||
            !normalized(r.morale) || !normalized(r.cohesion) || !normalized(r.fatigue) ||
            !normalized(r.march_launch_age) ||
            (r.retreat_waypoint && !Finite(*r.retreat_waypoint)) ||
            uint8_t(r.ai_action) > uint8_t(OrderType::MeleeAssault) ||
            r.rank_priority > RankPriority::MeleeFront || r.rank_layout > RankPriority::MeleeFront ||
            uint8_t(r.cavalry_phase) > uint8_t(CavalryPhase::Reform) ||
            !(r.charge_runup_m >= 0.f && r.charge_runup_m <= 12.f) ||
            r.separate_since > w.tick || r.contact_end_tick > w.tick ||
            r.melee_contact_since > w.tick ||
            r.melee_shock_contact_tick > w.tick || r.last_melee_shock_tick > w.tick ||
            ((r.melee_shock_contact_tick || r.last_melee_shock_tick) && !w.scenario.rules.regiment_tactics) ||
            ((r.melee_contact_since || r.melee_recovery_until) &&
             (!w.scenario.rules.regiment_tactics || !w.scenario.rules.sustained_melee)) ||
            (r.melee_contact_since && (!r.melee_engaged || r.melee_recovery_until)) ||
            (r.melee_recovery_until &&
             (r.melee_recovery_until <= w.tick || r.melee_recovery_until - w.tick > 34)) ||
            r.discipline_window_count > r.initial_count ||
            r.melee_attack_aspects > 3 ||
            !Finite(r.rout_direction) || Length(r.rout_direction) > 1.001f ||
            (r.individual_routing &&
             ((!w.scenario.rules.individual_rout && (!w.scenario.fortress || !r.rout_to_rally)) || !r.panic)) ||
            ((r.rout_to_rally || r.rout_progress_tick) && !r.individual_routing) ||
            r.rout_progress_tick > w.tick ||
            ((r.siege_assault_release || r.siege_firing_post) &&
             (!w.scenario.fortress || !IsSiegeAttacker(w, r.team))) ||
            (r.siege_firing_post && !Finite(*r.siege_firing_post)) ||
            (r.ai_target && !FindRegiment(w, r.ai_target)) ||
            (r.cavalry_target && !FindRegiment(w, r.cavalry_target)) ||
            (r.pursuit_target && !FindRegiment(w, r.pursuit_target)) ||
            (r.melee_opponent && !FindRegiment(w, r.melee_opponent)))
            return bad("invalid runtime regiment");
        std::set<uint32_t> occupied_posts;
        if (r.wall_detachment) {
            const auto &posts = wall_posts[r.id];
            const auto initial = std::ranges::lower_bound(w.scenario.regiments, r.id, {}, &RegimentSpec::id);
            if (r.pose != initial->pose || r.slots.size() != posts.size() || !r.route.empty() ||
                r.panic || r.following_officer || (r.order && !IsHolding(r.order->type)) ||
                !std::equal(r.slots.begin(), r.slots.end(), posts.begin(),
                            [](Pose post, const UnitSpec *unit) { return post == unit->pose; }))
                return bad("wall detachment moved from its original posts");
        }
        if (r.siege_target && (r.siege_target > w.siege_segments.size() || !IsSiegeAttacker(w, r.team) ||
            std::ranges::none_of(w.scenario.units, [&](const UnitSpec &unit) {
                return unit.regiment == r.id && unit.platform == BattlePlatform::Catapult;
            })))
            return bad("invalid catapult target order");
        for (auto p : r.slots)
            if (!Finite(p))
                return bad("invalid formation slot");
        for (auto p : r.route)
            if (!Finite(p))
                return bad("invalid route pose");
        if (r.artillery_supply) {
            const auto &cart = *r.artillery_supply;
            if (!Finite(cart.pose) || !Finite(cart.destination) ||
                cart.status > ArtillerySupplyStatus::Destroyed || cart.waypoint > cart.route.size() ||
                (cart.status != ArtillerySupplyStatus::EnRoute && !cart.route.empty()) ||
                std::ranges::any_of(cart.route, [](Vec3 point) { return !Finite(point); }) ||
                std::ranges::none_of(w.scenario.units, [&](const auto &unit) {
                    return unit.regiment == r.id && unit.platform == BattlePlatform::FieldGun;
                }))
                return bad("invalid artillery supply wagon");
        }
        if (r.march_corridor &&
            (s.schema_version != 4 || w.scenario.fortress || !r.march_corridor->deploy_columns ||
             r.formation.shape != FormationShape::Rectangle ||
             r.march_corridor->deploy_columns < r.formation.columns ||
             (!r.march_corridor->forming && r.march_corridor->deploy_columns == r.formation.columns)))
            return bad("invalid march corridor");
        if (r.march_lane) {
            const auto &lane = *r.march_lane;
            if (lane.yield_to) {
                const auto *ally = FindRegiment(w, lane.yield_to);
                if (!ally || ally->id == r.id || ally->team != r.team)
                    return bad("invalid allied march blocker");
            }
            if (!Finite(lane.waypoint) || !Finite(lane.goal) ||
                !(lane.stalled_seconds >= 0.f && lane.stalled_seconds <= MarchLane::StallSeconds) ||
                (!lane.detour.empty() && lane.detour.size() !=
                    (lane.yield_to ? MarchLane::YieldDetourPoints : MarchLane::MaxDetourPoints)) ||
                (lane.detour.empty() ? lane.next != 0 : lane.next >= lane.detour.size()) ||
                lane.recovery_attempts > MarchLane::MaxAttempts)
                return bad("invalid march lane");
            for (const Vec3 point : lane.detour)
                if (!Finite(point))
                    return bad("invalid march detour point");
        }
        if (const auto &transit = r.fortress_transit; transit &&
            (!transit->segment || transit->segment > w.siege_segments.size() ||
             SiegeSegmentIntact(w, transit->segment) || !transit->order ||
             !r.order || r.order->id != transit->order || r.order->type != OrderType::MoveTo ||
             r.order->status != OrderStatus::Active || r.order->point != transit->destination.position ||
             !Finite(transit->entry) || !Finite(transit->exit) || transit->entry == transit->exit ||
             !Finite(transit->destination) || !std::isfinite(transit->best_remaining_m) ||
             transit->best_remaining_m < 0.f || transit->progress_tick > w.tick))
            return bad("invalid fortress transit");
        for (auto id : r.units) {
            auto *u = FindUnit(w, id);
            if (!u || !u->alive || u->regiment != r.id || u->slot_index >= r.slots.size() ||
                (r.wall_detachment && !occupied_posts.insert(u->slot_index).second) ||
                (r.individual_routing && !r.route.empty() && u->rout_waypoint > r.route.size()) ||
                !members.insert(id.value).second)
                return bad("duplicate or missing live membership");
        }
        if (r.order &&
            (r.order->recipient != r.id || !ValidOrderShape(*r.order) || !valid_player_order(*r.order) ||
             uint8_t(r.order->status) > uint8_t(OrderStatus::Cancelled)))
            return bad("invalid current order");
        if (!ValidateOfficerOrderState(w, r))
            return bad("invalid officer order state");
        if (const auto id = AttachedInfantry(r)) {
            const auto *infantry = FindRegiment(w, id);
            if (!infantry || !r.autonomous_single_figure || r.flight_capable || r.units.size() != 1 ||
                infantry->autonomous_single_figure || infantry->wall_detachment || infantry->team != r.team)
                return bad("invalid infantry attachment");
        }
        const auto enemy_regiment = [&](RegimentId id) {
            const auto *enemy = FindRegiment(w, id);
            return enemy && enemy->team != r.team;
        };
        const bool designated = IsFireDesignation(r.fire_directive.mode);
        if (r.fire_discipline > FireDiscipline::Cease || !ValidFireDirective(r.fire_directive) ||
            (!designated && r.fire_directive.mode != RegimentFireMode::AtWill) ||
            (!r.manual_fire_control && (designated || r.fire_discipline != FireDiscipline::AtWill)) ||
            (r.fire_directive.target && !enemy_regiment(r.fire_directive.target)) ||
            (r.staff_fire_target && !enemy_regiment(r.staff_fire_target)))
            return bad("invalid regiment fire directive");
    }
    size_t controlled = 0;
    for (const auto &u : w.units) {
        if (u.alive && u.regiment && !members.contains(u.id.value))
            return bad("living unit missing from regiment");
        if (u.control == ControlMode::PlayerControlled) {
            ++controlled;
            if (w.controlled != u.id)
                return bad("control owner mismatch");
        }
    }
    if (controlled != (w.controlled ? 1u : 0u) || controlled > 1)
        return bad("invalid control ownership");
    if (!w.next_event_id || !w.next_order_id || w.last_launch_id >= w.next_event_id ||
        uint8_t(w.outcome) > uint8_t(BattleOutcome::Draw))
        return bad("invalid counters or outcome");
    std::set<uint64_t> attacks;
    for (auto &a : w.attacks)
        if (!a.id || !attacks.insert(a.id.value).second || a.id.value > w.last_launch_id ||
            !FindUnit(w, a.source) || (!FindUnit(w, a.target) && (a.target ||
                (!a.round_shot && !a.siege_segment && !a.siege_tower && !IsPersonalStrike(a.personal_result)))) ||
            a.due_tick <= w.tick ||
            !std::isfinite(a.damage) || a.damage < 0 || !std::isfinite(a.range_m) || a.range_m <= 0 ||
            ((a.charge || a.pursuit) && a.projectile) || (a.charge && a.pursuit) ||
            (a.siege_segment && (a.siege_segment > w.siege_segments.size() || a.target || !a.projectile ||
                                 a.round_shot || a.officer_arrow ||
                                 FindUnit(w, a.source)->platform != BattlePlatform::Catapult ||
                                 !IsSiegeAttacker(w, UnitTeam(w, *FindUnit(w, a.source))))) ||
            (a.siege_tower && (a.siege_tower > w.siege_towers.size() || a.target || !a.projectile ||
                 a.round_shot || a.officer_arrow || a.siege_segment ||
                 !IsFortressBallista(w, *FindUnit(w, a.source), FindRegiment(w, FindUnit(w, a.source)->regiment)))) ||
            (a.round_shot && (!a.projectile || FindUnit(w, a.source)->platform != BattlePlatform::FieldGun ||
                              !Finite(a.round_shot->origin) || !Finite(a.round_shot->aim))) ||
            (a.officer_arrow && (!w.scenario.rules.controlled_arrow_aim || !a.projectile || a.round_shot ||
                                 !Finite(a.officer_arrow->origin) || !Finite(a.officer_arrow->aim))) ||
            (a.personal_result != PersonalCombatResult::None &&
                (!IsPersonalStrike(a.personal_result) || !EligibleForPersonalCombat(w, *FindUnit(w, a.source)) ||
                 a.projectile || a.charge || a.pursuit || (!a.target && a.hit) ||
                 a.personal_side > PersonalCombatSide::Right ||
                 !std::isfinite(a.personal_aim_yaw) || std::abs(a.personal_aim_yaw) > Pi ||
                 !std::isfinite(a.personal_power) || a.personal_power < 1.f ||
                 a.personal_power > PersonalHeavyPower * PersonalCryPower)) ||
            (a.personal_result == PersonalCombatResult::None &&
                (a.personal_side != PersonalCombatSide::Center || a.personal_aim_yaw != 0.f || a.personal_power != 1.f)))
            return bad("invalid pending attack");
    for (const auto &cloud : w.smoke)
        if (!Finite(cloud.center) || !std::isfinite(cloud.radius_m) || cloud.radius_m <= 0.f ||
            cloud.expires_tick < w.tick)
            return bad("invalid smoke cloud");
    if (!std::is_sorted(w.accepted_sequences.begin(), w.accepted_sequences.end()) ||
        std::adjacent_find(w.accepted_sequences.begin(), w.accepted_sequences.end()) !=
            w.accepted_sequences.end() ||
        (!w.accepted_sequences.empty() && !w.accepted_sequences[0]))
        return bad("invalid accepted sequences");
    std::set<uint64_t> queued;
    std::map<std::pair<Tick, uint64_t>, unsigned> movement;
    for (auto &e : w.commands) {
        const bool waiting_for_passage = w.scenario.rules.tactical_command && w.scenario.fortress &&
            command::detail::WaitsForSafeRegimentTransition(e.command) && FindRegiment(w, e.command.regiment);
        if (!e.sequence || !queued.insert(e.sequence).second ||
            !std::binary_search(w.accepted_sequences.begin(), w.accepted_sequences.end(),
                                e.sequence) ||
            (e.tick < w.tick && !waiting_for_passage) ||
            uint8_t(e.command.kind) > uint8_t(CommandKind::PickUpStandard) ||
            !ValidPersonalCombatCommand(e.command) || !ValidOfficerOrderCommand(e.command) ||
            !ValidStandardPickupCommand(e.command) ||
            (e.command.kind == CommandKind::SetFlightAltitude && e.command.flight_altitude > FlightAltitude::High) ||
            (e.command.kind == CommandKind::CastSpell && !FindSpellSpec(e.command.spell)) ||
            (e.command.kind == CommandKind::SetRegimentFireDirective &&
             !ValidFireDirective(e.command.fire_directive)) ||
            e.command.formation.shape > FormationShape::Avalanche ||
            !ValidSlotStagger(e.command.formation.slot_stagger) ||
            (e.command.kind == CommandKind::SetRankPriority &&
             e.command.rank_priority > RankPriority::MeleeFront) ||
            (e.command.kind == CommandKind::SetRegimentFollowing &&
             e.command.follow_position > RegimentFollowPosition::RearRank) ||
            !Finite(e.command.pose) || !Finite(e.command.velocity) ||
            !ValidOrderShape(e.command.order))
            return bad("invalid queued command");
        if (e.command.kind == CommandKind::IssueCommandTask &&
            (!w.command_state || !command::ValidTaskRequest(e.command.command_task) ||
             (e.command.command_task.player_revision &&
                !valid_revision(*e.command.command_task.player_revision)) ||
             (e.command.command_task.addressed_regiment && !w.scenario.rules.tactical_command)))
            return bad("invalid queued command task");
        if (e.command.order.player_revision)
            return bad("queued order contains an assigned player revision");
        if (e.command.kind == CommandKind::MoveControlledUnit ||
            e.command.kind == CommandKind::FaceControlledUnit ||
            e.command.kind == CommandKind::JumpControlledUnit ||
            e.command.kind == CommandKind::ParryControlledUnit || e.command.kind == CommandKind::UseFortressLadder ||
            IsPersonalCombatMotion(e.command))
            movement[{e.tick, e.command.unit.value}] |= 1;
        if (e.command.kind == CommandKind::ExternalPoseSample) {
            if (e.command.sample_tick != e.tick)
                return bad("external sample tick mismatch");
            movement[{e.tick, e.command.unit.value}] |= 2;
        }
    }
    for (auto &entry : movement)
        if (entry.second == 3)
            return bad("conflicting movement queue");
    for (auto &o : w.pending_orders)
        if (!o.id || !FindRegiment(w, o.recipient) || o.id.value >= w.next_order_id ||
            !ValidOrderShape(o) || !valid_player_order(o) || uint8_t(o.status) > uint8_t(OrderStatus::Cancelled))
            return bad("invalid pending order");
    if (w.scenario.command_setup.has_value() != w.command_state.has_value())
        return bad("command runtime is missing or has no scenario setup");
    if (!ValidHeroism(w) || (s.schema_version == 2 && w.scenario.rules.hero_era != HeroEra::None))
        return bad("invalid heroism state");
    if (!ValidRegimentStandards(w))
        return bad("invalid regimental standard state");
    if (w.command_state) {
        auto command_valid = command::ValidateCommandState(w, *w.command_state);
        if (!command_valid)
            return {command_valid.status, {}, command_valid.diagnostics};
    }
    const RegimentState *following = nullptr;
    for (const auto &r : w.regiments) {
        if ((r.command_rank_released && (r.following_officer || !w.controlled)) ||
            r.follow_position > RegimentFollowPosition::FrontRank ||
            (r.follow_position != RegimentFollowPosition::BehindOfficer && !r.following_officer))
            return bad("invalid regiment follow position");
        if (!r.following_officer && !r.follow_replan_tick)
            continue;
        if (following || r.units.empty() || !r.following_officer ||
            r.following_officer != w.controlled ||
            !CanContinueRegimentFollow(w, r.following_officer, r.id))
            return bad("invalid regiment follow ownership");
        following = &r;
    }
    if (const auto *officer = FindUnit(w, w.controlled); officer && officer->rear_rank_march &&
        (!following || following->follow_position == RegimentFollowPosition::BehindOfficer))
        return bad("rear march intent without rear command");
    return {Status::Ok, std::move(w), {}};
}
namespace {
struct Hash {
    uint64_t h{14695981039346656037ull};
    void n(uint64_t v) {
        for (int i = 0; i < 8; ++i) {
            h ^= v & 255;
            h *= 1099511628211ull;
            v >>= 8;
        }
    };
    void f(float v) {
        n(std::bit_cast<uint32_t>(v));
    }
    void text(const std::string &s) {
        n(s.size());
        for (unsigned char c : s)
            n(c);
    }
    void vec(Vec3 p) {
        f(p.x);
        f(p.y);
        f(p.z);
    }
    void pose(Pose p) {
        vec(p.position);
        f(p.yaw);
    }
    void formation(FormationSpec s) {
        n(s.columns);
        f(s.spacing_m);
        f(s.body_radius_m);
        if (s.shape != FormationShape::Rectangle) {
            n(0x5348415045ull);
            n(uint8_t(s.shape));
        }
        if (s.slot_stagger != 0.f) {
            n(0x53544147474552ull);
            f(s.slot_stagger);
        }
    }
    void weapon(const WeaponSpec &s) {
        f(s.damage);
        f(s.range);
        n(s.cooldown_ticks);
        n(s.windup_ticks);
        f(s.projectile_speed_mps);
        f(s.base_accuracy);
    }
    void order(const Order &o) {
        n(o.id.value);
        n(o.issuer.value);
        n(o.recipient.value);
        n(uint8_t(o.type));
        n(uint64_t(o.priority));
        vec(o.point);
        n(o.target_unit.value);
        n(o.target_regiment.value);
        n(o.created_tick);
        n(o.delivery_tick);
        n(o.expiry_tick);
        n(uint8_t(o.status));
        if (o.player_direct)
            text("player direct order");
        if (o.pace != MovementPace::Walk || o.facing || o.move_columns) {
            text("field maneuver");
            n(uint8_t(o.pace));
            n(o.facing.has_value());
            if (o.facing)
                f(*o.facing);
            n(o.move_columns.value_or(0));
        }
        if (o.maneuver_group) {
            text("formation translation");
            n(o.maneuver_group);
        }
        if (o.player_revision) {
            text("personal order revision");
            n(o.player_revision->tick);
            n(o.player_revision->sequence);
        }
    }
    void cmd(const CommandEnvelope &e) {
        n(e.tick);
        n(e.sequence);
        const auto &c = e.command;
        n(uint8_t(c.kind));
        order(c.order);
        n(c.regiment.value);
        formation(c.formation);
        n(c.unit.value);
        n(c.target.value);
        vec(c.velocity);
        pose(c.pose);
        n(c.sample_tick);
        n(command::CommandTaskHash(c.command_task));
        if (c.kind == CommandKind::SetSkirmishers)
            n(c.skirmishers_enabled);
        if (c.kind == CommandKind::SetRegimentFollowing)
            n(c.follow_enabled);
        if (c.kind == CommandKind::SetRegimentFollowing && c.follow_position == RegimentFollowPosition::RearRank)
            text("rear rank follow");
        if (c.kind == CommandKind::MoveControlledUnit && c.rear_rank_march)
            text("rear rank march");
        if (c.kind == CommandKind::SetRankPriority)
            n(uint8_t(c.rank_priority));
        if (c.kind == CommandKind::SetStationaryThreatFacing)
            n(c.stationary_threat_facing);
        if (c.kind == CommandKind::SetMagicCircleAutomation) {
            n(c.manual_power_ring_team.has_value());
            if (c.manual_power_ring_team)
                n(uint64_t(*c.manual_power_ring_team));
            n(c.stationary_death_ring_team.has_value());
            if (c.stationary_death_ring_team)
                n(uint64_t(*c.stationary_death_ring_team));
        }
        if (c.kind == CommandKind::SetRegimentFireDirective) {
            n(uint8_t(c.fire_directive.mode));
            n(c.fire_directive.target.value);
            vec(c.fire_directive.point);
        }
        if (c.kind == CommandKind::SetRegimentBatteryDeployed)
            n(c.battery_deployed);
        if (c.kind == CommandKind::OrderSiegeAttack || c.kind == CommandKind::ClaimSiegeEquipment ||
            c.kind == CommandKind::OperateSiegeEquipment)
            n(c.siege_segment);
        if (c.kind == CommandKind::SetFlightAltitude)
            n(uint8_t(c.flight_altitude));
        if (c.kind == CommandKind::PersonalCombat) {
            n(uint8_t(c.personal_action));
            n(uint8_t(c.personal_side));
        }
        if (c.kind == CommandKind::OfficerOrder)
            n(uint8_t(c.officer_order));
        if (c.kind == CommandKind::CastSpell) {
            n(uint8_t(c.spell));
            if (c.spell_boost != SpellBoost::None || c.spell_extra_mana || c.spell_additional_range_mana) {
                text("spell boost");
                n(uint8_t(c.spell_boost));
                n(uint64_t(c.spell_extra_mana));
                n(uint64_t(c.spell_additional_range_mana));
            }
            if (c.spell_option != SpellOption::Default) {
                text("spell option");
                n(uint8_t(c.spell_option));
            }
            if (c.siege_segment || c.spell > SpellKind::NatureBear)
                n(c.siege_segment);
        }
    }
    void unit(const UnitSpec &u) {
        n(u.id.value);
        n(u.regiment.value);
        text(u.name);
        if (!u.regiment)
            n(uint64_t(u.independent_team));
        pose(u.pose);
        f(u.health);
        f(u.speed);
        f(u.armour);
        f(u.archer_skill);
        n(u.archer);
        if (u.troop != UnitTroop::Infantry) {
            text("unit troop");
            n(uint8_t(u.troop));
        }
        if (u.cavalry != CavalryClass::None || u.ranged_weapon != RangedWeapon::None ||
            u.ammunition) {
            text("troop field profile");
            n(uint8_t(u.cavalry));
            n(uint8_t(u.ranged_weapon));
            n(u.ammunition);
        }
        if (u.platform != BattlePlatform::None) {
            text("battle platform");
            n(uint8_t(u.platform));
        }
        if (u.field_gun_class != FieldGunClass::Heavy) {
            text("field gun class");
            n(uint8_t(u.field_gun_class));
        }
        n(uint64_t(u.legacy_id));
        weapon(u.weapon);
        if (u.ranged_attack) {
            text("secondary javelin attack");
            weapon(*u.ranged_attack);
        }
        if (u.kneeling_fire)
            text("kneeling fire");
        if (u.d20) {
            text("D20 profile");
            n(uint64_t(u.d20->attack_bonus));
            n(uint64_t(u.d20->defense));
            if (u.d20->magic_resistance != D20Profile{}.magic_resistance) {
                text("magic resistance");
                n(uint64_t(u.d20->magic_resistance));
            }
        }
        if (u.time_skiff)
            text("flying skiff");
        if (u.dragon_body_wound_limit) {
            text("dragon wound limit");
            n(u.dragon_body_wound_limit);
        }
        if (u.orc || u.orc_chief || u.pikeman) {
            text("hero troop roles");
            n(u.orc);
            n(u.orc_chief);
            n(u.pikeman);
        }
        if (u.monster_kind != MonsterKind::None) {
            text("monster kind");
            n(uint8_t(u.monster_kind));
        }
        if (u.bansrot != BansrotProfile::None) {
            text("Bansrot profile");
            n(uint8_t(u.bansrot));
        }
        if (u.royal_heavy_knight)
            text("royal heavy knight");
        if (u.raiseable_skeleton)
            text("raiseable skeleton");
        n(u.equipment.size());
        for (auto i : u.equipment)
            n(i);
    }
};
} // namespace
uint64_t StateHash(const World &w) {
    Hash h;
    h.n(w.tick);
    h.n(w.seed);
    h.n(w.next_event_id);
    h.n(w.next_order_id);
    h.n(w.last_launch_id);
    h.n(uint8_t(w.outcome));
    h.n(uint64_t(w.winner_team));
    h.n(w.controlled.value);
    const auto &rules = w.scenario.rules;
    if (rules.hero_era != HeroEra::None) {
        h.text("hero era");
        h.n(uint8_t(rules.hero_era));
    }
    if (!w.claimed_wall_bays.empty()) {
        h.text("claimed wall bays");
        h.n(w.claimed_wall_bays.size());
        for (const auto point : w.claimed_wall_bays)
            h.vec(point);
    }
    const auto hash_regiment_profile = [&](const RegimentSpec &r) {
        if (r.loose_skirmish)
            h.text("loose skirmish");
        if (r.wall_detachment)
            h.text("wall detachment");
        if (r.siege_testudo)
            h.text("siege testudo");
        if (r.disallow_temporary_command)
            h.text("disallow temporary command");
        if (r.requires_undead_leadership)
            h.text("undead leadership required");
        if (r.center_command_ranks)
            h.text("centered command ranks");
        if (r.flight_capable)
            h.text("pegasus flight");
        if (r.autonomous_single_figure)
            h.text("autonomous single figure");
        if (r.initial_morale != 1.f) {
            h.text("initial morale");
            h.f(r.initial_morale);
        }
        if (r.long_range_skirmish)
            h.text("long range skirmish");
        if (r.disallow_testudo)
            h.text("disallow testudo");
        if (r.deployment_ticks || r.initial_fatigue != 0.f) {
            h.text("regiment deployment");
            h.n(r.deployment_ticks);
            h.f(r.initial_fatigue);
        }
    };
    h.n(w.units.size());
    for (const auto &u : w.units) {
        h.unit(u);
        h.n(u.alive);
        if (u.time_returned)
            h.text("time return");
        if (u.magic_mana_adjustment || u.fallen_magic_tick) {
            h.text("unit magic runtime");
            h.n(uint64_t(u.magic_mana_adjustment));
            h.n(u.fallen_magic_tick);
        }
        if (u.soul_lantern_spent_cycle) {
            h.text("soul lantern");
            h.n(u.soul_lantern_spent_cycle);
        }
        if (u.shaman_mana_spent_cycle) {
            h.text("shaman mana");
            h.n(u.shaman_mana_spent_cycle);
        }
        h.n(uint8_t(u.control));
        h.pose(u.slot);
        h.n(u.slot_index);
        h.n(u.ready_tick);
        h.vec(u.desired_velocity);
        if (u.rear_rank_march)
            h.text("rear rank march");
        h.n(u.attack_target.value);
        if (u.time_skiff_climb_until) {
            h.text("skiff climb");
            h.n(u.time_skiff_climb_until);
        }
        if (u.perfect_reply_until) {
            h.text("perfect reply");
            h.n(u.perfect_reply_until);
        }
        if (u.melee_threat || u.melee_threat_until || u.officer_defeat_counted) {
            h.text("hero contact");
            h.n(u.melee_threat.value);
            h.n(u.melee_threat_until);
            h.n(u.officer_defeat_counted);
        }
        if (u.dragon_wounds != DragonWounds{}) {
            h.text("dragon wounds");
            h.n(u.dragon_wounds.head);
            h.n(u.dragon_wounds.torso);
            h.n(u.dragon_wounds.forelegs);
            h.n(u.dragon_wounds.wings);
            h.n(u.dragon_wounds.tail);
        }
        if (u.fortress_descending)
            h.text("fortress descending");
        if (u.jump_started_tick || u.parry_ready_tick) {
            h.text("personal actions");
            h.n(u.jump_started_tick);
            h.f(u.jump_base_z);
            h.n(u.parry_until);
            h.n(u.parry_ready_tick);
            h.f(u.parry_yaw);
        }
        if (const auto &s = u.personal_combat; s != PersonalCombatState{}) {
            h.text("officer personal combat");
            h.n(s.charge_start);
            h.n(s.strike_ready_tick);
            h.n(s.heavy_recovery_until);
            h.n(s.perfect_parry_until);
            h.n(s.counter_target.value);
            h.n(s.counter_until);
            h.vec(s.dodge_direction);
            h.n(s.dodge_until);
            h.n(s.dodge_ready_tick);
            h.n(s.shove_ready_tick);
            h.n(s.cry_until);
            h.n(s.cry_ready_tick);
            h.n(s.stagger_until);
            h.n(uint8_t(s.queued_strike.result));
            h.n(uint8_t(s.queued_strike.side));
            h.f(s.queued_strike.aim_yaw);
            h.n(s.queued_strike.target.value);
        }
        if (u.ammunition)
            h.n(u.ammunition_remaining);
        if (u.ranged_ready_tick) {
            h.text("secondary javelin cooldown");
            h.n(u.ranged_ready_tick);
        }
        if (u.kneeling_fire_tick) {
            h.text("kneeling fire tick");
            h.n(u.kneeling_fire_tick);
        }
        if (u.field_gun_deploy_until) {
            h.text("field gun deployment");
            h.n(u.field_gun_deploy_until);
        }
        if (u.rout_waypoint) {
            h.text("rout_waypoint");
            h.n(u.rout_waypoint);
        }
        if (u.dagger_drawn || u.skirmisher || u.skirmisher_returning || u.bypassing ||
            u.dagger_ready_tick || u.contact_travel != Vec3{}) {
            h.text("local combat");
            h.n(u.dagger_drawn);
            h.n(u.skirmisher);
            h.n(u.skirmisher_returning);
            h.n(u.bypassing);
            h.n(u.dagger_ready_tick);
            h.vec(u.contact_travel);
        }
        if (u.melee_bypass_side || u.melee_bypass_retry_tick) {
            h.text("melee bypass route");
            h.n(uint64_t(u.melee_bypass_side + 1));
            h.n(u.melee_bypass_retry_tick);
        }
    }
    h.n(w.regiments.size());
    for (const auto &r : w.regiments) {
        h.n(r.id.value);
        if (r.flight_capable) {
            h.n(uint8_t(r.flight_altitude));
            h.n(r.manual_flight_control);
        }
        if (r.siege_target) {
            h.text("catapult target");
            h.n(r.siege_target);
        }
        h.n(uint64_t(r.team));
        h.text(r.name);
        h.pose(r.pose);
        h.formation(r.formation);
        if (r.manual_frontage)
            h.text("manual_frontage");
        h.f(r.speed);
        h.f(r.turn_rate);
        h.vec(r.rally_point);
        if (r.skirmisher_count) {
            h.text("skirmisher count");
            h.n(r.skirmisher_count);
        }
        hash_regiment_profile(r);
        h.n(r.units.size());
        for (auto id : r.units)
            h.n(id.value);
        h.n(r.slots.size());
        for (auto p : r.slots)
            h.pose(p);
        h.n(r.route.size());
        for (auto p : r.route)
            h.pose(p);
        h.n(r.waypoint);
        if (const auto &transit = r.fortress_transit) {
            h.text("fortress transit");
            h.n(transit->segment);
            h.n(transit->order.value);
            h.vec(transit->entry);
            h.vec(transit->exit);
            h.pose(transit->destination);
            h.f(transit->best_remaining_m);
            h.n(transit->progress_tick);
        }
        if (r.march_corridor) {
            h.text("march corridor");
            h.n(r.march_corridor->deploy_columns);
            h.n(r.march_corridor->forming);
        }
        if (r.march_lane) {
            const auto &lane = *r.march_lane;
            h.text("march lane");
            h.pose(lane.waypoint);
            h.pose(lane.goal);
            h.n(lane.order.value);
            h.f(lane.stalled_seconds);
            h.n(lane.detour.size());
            for (const Vec3 point : lane.detour)
                h.vec(point);
            h.n(lane.next);
            h.n(lane.recovery_attempts);
            if (lane.yield_to) {
                h.text("yield to ally");
                h.n(lane.yield_to.value);
            }
        }
        if (r.retreat_waypoint) {
            h.text("retreat waypoint");
            h.vec(*r.retreat_waypoint);
        }
        h.n(r.order.has_value());
        if (r.order)
            h.order(*r.order);
        if (r.personal_order) {
            const auto &p = *r.personal_order;
            h.text("personal order lifecycle");
            h.n(p.revision.tick);
            h.n(p.revision.sequence);
            h.n(p.officer.value);
            h.n(p.order.value);
            h.n(uint8_t(p.completion));
            h.n(uint8_t(p.end));
            h.vec(p.objective);
        }
        if (const auto &hero = r.hero; hero != HeroSupport{}) {
            h.text("hero support");
            h.n(hero.push_until);
            h.n(hero.march_until);
            h.n(hero.ready_tick);
            h.n(hero.volley_until);
            h.n(hero.holding_since);
            h.n(hero.volley_leader.value);
            h.n(hero.holder.value);
            h.n(hero.fallen_bearer.value);
            h.vec(hero.fall_point);
            h.n(hero.hold_until);
            h.n(hero.reserve_used);
        }
        if (const auto &state = r.officer_order; state != OfficerOrderState{}) {
            h.text("officer order");
            h.n(uint8_t(state.action));
            h.n(state.issuer.value);
            h.n(state.standard.value);
            h.n(state.movement_order.value);
            h.n(state.started_tick);
            h.n(state.active_until);
            h.n(state.started_follow);
            for (const auto ready : state.ready_ticks)
                h.n(ready);
        }
        h.n(r.initial_count);
        h.n(r.panic);
        h.n(r.calm_counter);
        h.n(r.last_damage_tick);
        if (r.artillery_pressure > 0.f) {
            h.text("artillery pressure");
            h.f(r.artillery_pressure);
        }
        if (r.last_hostile_shot_tick) {
            h.text("last_hostile_shot_tick");
            h.n(r.last_hostile_shot_tick);
        }
        if (r.ranged_gap_since) {
            h.text("ranged_gap_since");
            h.n(r.ranged_gap_since);
        }
        if (r.breach_rearm_tick) {
            h.text("breach_rearm_tick");
            h.n(r.breach_rearm_tick);
        }
        h.n(r.panic_loss_count);
        h.n(r.decision_tick);
        h.n(r.decision_until);
        h.n(uint8_t(r.ai_action));
        h.n(r.ai_target.value);
        if (r.rank_priority != RankPriority::Automatic || r.rank_layout != RankPriority::Automatic) {
            h.text("regiment ranks");
            h.n(uint8_t(r.rank_priority));
            h.n(uint8_t(r.rank_layout));
        }
        if (r.manual_fire_control || r.staff_fire_target) {
            h.text("regiment fire directive");
            h.n(r.manual_fire_control);
            h.n(uint8_t(r.fire_discipline));
            h.n(uint8_t(r.fire_directive.mode));
            h.n(r.fire_directive.target.value);
            h.vec(r.fire_directive.point);
            h.n(r.staff_fire_target.value);
        }
        if (r.battery_limbered)
            h.text("battery limbered");
        if (r.command_rank_released)
            h.text("officer released command files");
        if (r.following_officer || r.follow_replan_tick) {
            h.text("regiment follow");
            h.n(r.following_officer.value);
            h.n(r.follow_replan_tick);
            if (r.follow_position == RegimentFollowPosition::RearRank)
                h.text("rear rank follow");
            else if (r.follow_position == RegimentFollowPosition::FrontRank)
                h.text("front rank follow");
        }
        if (r.melee_engaged || r.skirmishers_enabled) {
            h.text("regiment engagement");
            h.n(r.melee_engaged);
            h.n(r.skirmishers_enabled);
        }
        if (rules.regiment_tactics || r.morale != 1.f || r.cohesion != 1.f ||
            r.fatigue != 0.f || r.disordered) {
            h.text("regiment discipline");
            h.f(r.morale);
            h.f(r.cohesion);
            h.f(r.fatigue);
            h.n(r.disordered);
        }
        if (r.cavalry_phase != CavalryPhase::None || r.cavalry_target || r.pursuit_target ||
            r.melee_opponent || r.charge_runup_m != 0.f || r.cavalry_phase_until ||
            r.brace_ready_tick || r.pursuit_check_tick || r.separate_since || r.contact_end_tick ||
            r.braced || r.discipline_window_count || r.discipline_window_until || r.ranged_losses ||
            r.melee_losses || r.melee_kills || r.ranged_checked || r.rear_checked ||
            r.retreat_overlap || r.cannot_rally || r.rout_direction != Vec3{}) {
            h.text("regiment field combat");
            h.n(uint8_t(r.cavalry_phase));
            h.n(r.cavalry_target.value);
            h.n(r.pursuit_target.value);
            h.n(r.melee_opponent.value);
            h.f(r.charge_runup_m);
            h.n(r.cavalry_phase_until);
            h.n(r.brace_ready_tick);
            h.n(r.pursuit_check_tick);
            h.n(r.separate_since);
            h.n(r.contact_end_tick);
            h.n(r.braced);
            h.n(r.discipline_window_count);
            h.n(r.discipline_window_until);
            h.n(r.ranged_losses);
            h.n(r.melee_losses);
            h.n(r.melee_kills);
            h.n(r.ranged_checked);
            h.n(r.rear_checked);
            h.n(r.retreat_overlap);
            h.n(r.cannot_rally);
            h.vec(r.rout_direction);
        }
        if (r.individual_routing) {
            h.text("individual_routing");
            h.n(r.rout_to_rally);
            h.n(r.rout_progress_tick);
        }
        if (r.siege_assault_release) {
            h.text("siege assault release");
            h.n(*r.siege_assault_release);
        }
        if (r.siege_firing_post) {
            h.text("siege firing post");
            h.vec(r.siege_firing_post->position);
            h.f(r.siege_firing_post->yaw);
        }
        if (r.melee_attack_aspects) {
            h.text("melee attack aspects");
            h.n(r.melee_attack_aspects);
        }
        if (r.march_launch_age) {
            h.text("march launch");
            h.f(r.march_launch_age);
        }
        if (r.melee_shock_contact_tick || r.last_melee_shock_tick) {
            h.text("directional melee shock");
            h.n(r.melee_shock_contact_tick);
            h.n(r.last_melee_shock_tick);
        }
        if (r.melee_contact_since || r.melee_recovery_until) {
            h.text("sustained melee");
            h.n(r.melee_contact_since);
            h.n(r.melee_recovery_until);
        }
        if (r.artillery_supply) {
            const auto &cart = *r.artillery_supply;
            h.text("artillery supply");
            h.pose(cart.pose);
            h.n(uint8_t(cart.status));
            h.vec(cart.destination);
            h.n(cart.waypoint);
            h.n(cart.replan_tick);
            h.n(cart.route.size());
            for (const auto point : cart.route)
                h.vec(point);
        }
    }
    for (const auto &o : w.officers) {
        h.n(o.id.value);
        h.n(o.unit.value);
        h.n(o.role);
        h.f(o.charisma);
        h.f(o.tactic_mind);
        h.f(o.lead_skill);
        h.f(o.lead_dist);
        h.n(uint64_t(o.legacy_id));
        if (o.magic_school != MagicSchool::None) {
            h.text("magic school");
            h.n(uint8_t(o.magic_school));
        }
        if (o.magic_circle)
            h.text("magic circle");
        if (o.simplification_medallion)
            h.text("simplification medallion");
        if (o.magic_school == MagicSchool::Time) {
            h.n(o.time_mana_crystals);
            h.n(uint8_t(o.time_ring));
        }
    }
    h.n(w.attacks.size());
    for (auto &a : w.attacks) {
        h.n(a.id.value);
        h.n(a.source.value);
        h.n(a.target.value);
        h.n(a.due_tick);
        h.f(a.damage);
        h.n(a.hit);
        h.f(a.range_m);
        h.n(a.projectile);
        if (a.charge || a.pursuit) {
            h.text("field strike");
            h.n(a.charge);
            h.n(a.pursuit);
        }
        if (a.round_shot) {
            h.text("round shot trajectory");
            h.vec(a.round_shot->origin);
            h.vec(a.round_shot->aim);
        }
        if (a.officer_arrow) {
            h.text("officer arrow trajectory");
            h.vec(a.officer_arrow->origin);
            h.vec(a.officer_arrow->aim);
        }
        if (a.siege_segment) {
            h.text("catapult stone at fortress");
            h.n(a.siege_segment);
        }
        if (a.siege_tower) {
            h.text("ballista bolt at siege tower");
            h.n(a.siege_tower);
        }
        if (a.player_launched)
            h.text("player launched");
        if (a.personal_result != PersonalCombatResult::None) {
            h.text("officer personal strike");
            h.n(uint8_t(a.personal_result));
            h.n(uint8_t(a.personal_side));
            h.f(a.personal_aim_yaw);
            h.f(a.personal_power);
        }
    }
    h.n(w.pending_orders.size());
    for (auto &o : w.pending_orders)
        h.order(o);
    h.n(w.commands.size());
    for (auto &e : w.commands)
        h.cmd(e);
    h.n(w.accepted_sequences.size());
    for (auto s : w.accepted_sequences)
        h.n(s);
    h.f(rules.panic_fraction);
    h.n(rules.calm_ticks);
    h.n(rules.ranged_cohorts);
    h.f(rules.rally_tolerance_m);
    h.f(rules.rally_safe_radius_m);
    if (rules.local_melee)
        h.text("local_melee");
    if (rules.regiment_tactics)
        h.text("regiment_tactics");
    if (rules.risky_volley)
        h.text("risky_volley");
    if (rules.adaptive_battle)
        h.text("adaptive_battle");
    if (rules.linear_infantry)
        h.text("linear_infantry");
    if (rules.mixed_rank_tactics)
        h.text("mixed_rank_tactics");
    if (rules.formed_fire_on_skirmishers)
        h.text("formed_fire_on_skirmishers");
    if (rules.sustained_melee)
        h.text("sustained_melee");
    if (rules.controlled_arrow_aim)
        h.text("controlled_arrow_aim");
    if (rules.local_player_signals)
        h.text("local_player_signals");
    if (rules.close_ranged_casualty_gaps)
        h.text("close_ranged_casualty_gaps");
    if (rules.magic_cycle_seconds != Rules{}.magic_cycle_seconds || rules.reference_grave_mana) {
        h.text("magic rules");
        h.n(rules.magic_cycle_seconds);
        h.n(rules.reference_grave_mana);
    }
    if (rules.automatic_magic)
        h.text("automatic magic");
    if (rules.manual_power_ring_team) {
        h.text("manual_power_ring_team");
        h.n(uint64_t(*rules.manual_power_ring_team));
    }
    if (rules.stationary_death_ring_team) {
        h.text("stationary_death_ring_team");
        h.n(uint64_t(*rules.stationary_death_ring_team));
    }
    if (rules.individual_rout)
        h.text("individual_rout");
    if (rules.stationary_threat_facing) {
        h.text("stationary_threat_facing");
        h.n(*rules.stationary_threat_facing);
    }
    if (rules.meeting_engagement)
        h.text("meeting_engagement");
    if (rules.tactical_command)
        h.text("tactical_command");
    if (!w.scenario.skirmisher_cover.empty()) {
        h.text("skirmisher scenery");
        h.n(w.scenario.skirmisher_cover.size());
        for (const auto &cover : w.scenario.skirmisher_cover) {
            h.vec(cover.center);
            h.f(cover.radius);
        }
    }
    if (!w.scenario.siege_mantlets.empty()) {
        h.text("siege mantlets");
        h.n(w.scenario.siege_mantlets.size());
        for (const auto &pose : w.scenario.siege_mantlets)
            h.pose(pose);
    }
    h.n(w.scenario.obstacles.size());
    for (auto &o : w.scenario.obstacles) {
        h.f(o.min_x);
        h.f(o.min_y);
        h.f(o.max_x);
        h.f(o.max_y);
        if (o.blocks_projectiles)
            h.text("projectile cover");
        if (o.feature != TerrainFeature::Barrier) {
            h.text("terrain feature");
            h.n(uint8_t(o.feature));
        }
    }
    if (const auto &hill = w.scenario.hill) {
        h.text("terrain hill");
        h.f(hill->radius_x_m);
        h.f(hill->radius_y_m);
        h.f(hill->height_m);
        h.f(hill->crest_fraction);
        if (hill->relief != TerrainRelief::CentralHill)
            h.n(uint8_t(hill->relief));
    }
    if (const auto &objective = w.scenario.objective) {
        h.text("battle objective");
        h.vec(objective->center);
        h.f(objective->radius_m);
        h.n(uint64_t(objective->defending_team));
    }
    if (const auto &bounds = w.scenario.field_bounds) {
        h.text("battlefield bounds");
        h.f(bounds->half_width_m);
        h.f(bounds->half_height_m);
    }
    if (const auto &fort = w.scenario.fortress) {
        h.text("fortress");
        h.vec(fort->center);
        h.f(fort->half_width);
        h.f(fort->half_height);
        h.f(fort->wall_half_thickness);
        h.f(fort->walk_height);
        if (fort->defending_team) {
            h.text("fortress defending team");
            h.n(uint64_t(fort->defending_team));
        }
        if (fort->gate_y_offset != 0.f) {
            h.text("fortress gate offset");
            h.f(fort->gate_y_offset);
        }
        if (fort->terraced_keep)
            h.text("fortress terraced keep");
        if (fort->additional_attack_ladder) {
            h.text("additional attack ladder");
            h.vec(*fort->additional_attack_ladder);
        }
        if (!fort->extra_attack_ladders.empty()) {
            h.text("extra attack ladders");
            h.n(fort->extra_attack_ladders.size());
            for (const auto point : fort->extra_attack_ladders)
                h.vec(point);
        }
        for (const auto point : fort->ladder_feet)
            h.vec(point);
        for (const auto point : fort->ladder_tops)
            h.vec(point);
    }
    if (!w.siege_segments.empty()) {
        h.text("siege segments");
        h.n(w.siege_segments.size());
        for (size_t i = 0; i < w.siege_segments.size(); ++i) {
            const auto &spec = w.scenario.siege_segments[i];
            h.n(uint8_t(spec.kind));
            h.f(spec.bounds.min_x);
            h.f(spec.bounds.min_y);
            h.f(spec.bounds.max_x);
            h.f(spec.bounds.max_y);
            h.n(w.siege_segments[i].remaining_hits);
            if (const auto capture = w.siege_segments[i].gate_capture_ticks) {
                h.text("gatehouse capture");
                h.n(capture);
            }
        }
    }
    if (!w.gate_jams.empty()) {
        h.text("gate blockages");
        h.n(w.gate_jams.size());
        for (const auto &jam : w.gate_jams) {
            h.n(jam.segment);
            h.n(jam.unit.value);
            h.n(jam.waiting.value);
            h.vec(jam.entry);
            h.vec(jam.exit);
            h.vec(jam.position);
            h.n(jam.stalled_since);
            h.n(jam.observed_tick);
            h.n(jam.marked_tick);
            h.n(jam.cleared_tick);
        }
    }
    if (!w.fortress_climbs.empty()) {
        h.text("fortress climbs");
        h.n(w.fortress_climbs.size());
        for (const auto &climb : w.fortress_climbs) {
            h.n(climb.unit.value);
            h.n(climb.departure);
            h.n(climb.queued_tick);
            h.n(climb.requested_tick);
            h.n(climb.observed_tick);
            h.n(climb.stalled_ticks);
            h.vec(climb.sample);
            h.n(climb.underway);
            h.n(climb.landing.has_value());
            if (climb.landing)
                h.vec(*climb.landing);
        }
    }
    if (!w.siege_equipment.empty()) {
        h.text("siege equipment");
        h.n(w.siege_equipment.size());
        for (const auto &equipment : w.siege_equipment) {
            h.n(uint8_t(equipment.kind));
            h.n(uint8_t(equipment.phase));
            h.pose(equipment.pose);
            h.n(equipment.crew_regiment.value);
            for (const auto unit : equipment.crew)
                h.n(unit.value);
            h.n(equipment.phase_started);
            h.n(equipment.impact_tick);
            h.n(equipment.siege_segment);
            if (equipment.approach_order)
                h.n(equipment.approach_order.value);
            if (equipment.withdrawal_target)
                h.pose(*equipment.withdrawal_target);
            if (equipment.outer_landing) {
                h.text("outer ladder landing");
                h.vec(*equipment.outer_landing);
            }
        }
    }
    if (!w.siege_mantlets.empty()) {
        h.text("moving siege mantlets");
        h.n(w.siege_mantlets.size());
        for (const auto &mantlet : w.siege_mantlets) {
            h.pose(mantlet.pose);
            h.n(mantlet.regiment.value);
            for (const auto id : mantlet.pushers)
                h.n(id.value);
        }
    }
    if (!w.siege_towers.empty()) {
        h.text("moving siege towers");
        h.n(w.siege_towers.size());
        for (const auto &tower : w.siege_towers) {
            h.pose(tower.pose);
            h.vec(tower.landing);
            h.n(tower.regiment.value);
            h.n(uint8_t(tower.phase));
            h.n(tower.phase_started);
            h.n(tower.remaining_hits);
            for (const auto id : tower.passengers)
                h.n(id.value);
            if (std::ranges::any_of(tower.boarders, [](const auto &boarder) { return bool(boarder.unit); })) {
                h.text("siege tower boarders");
                for (const auto &boarder : tower.boarders) {
                    h.n(boarder.unit.value);
                    h.n(uint8_t(boarder.phase));
                }
            }
        }
    }
    if (!w.smoke.empty()) {
        h.text("gunpowder smoke");
        h.n(w.smoke.size());
        for (const auto &cloud : w.smoke) {
            h.vec(cloud.center);
            h.f(cloud.radius_m);
            h.n(cloud.expires_tick);
        }
    }
    h.n(w.scenario.schema_version);
    h.n(w.scenario.command_setup.has_value());
    if (w.scenario.command_setup)
        h.n(command::CommandSetupHash(*w.scenario.command_setup));
    h.n(w.scenario.units.size());
    for (auto &u : w.scenario.units)
        h.unit(u);
    h.n(w.scenario.regiments.size());
    for (auto &r : w.scenario.regiments) {
        h.n(r.id.value);
        h.n(uint64_t(r.team));
        h.text(r.name);
        h.pose(r.pose);
        h.formation(r.formation);
        h.f(r.speed);
        h.f(r.turn_rate);
        h.vec(r.rally_point);
        if (r.skirmisher_count) {
            h.text("skirmisher count");
            h.n(r.skirmisher_count);
        }
        hash_regiment_profile(r);
    }
    h.n(w.scenario.officers.size());
    for (auto &o : w.scenario.officers) {
        h.n(o.id.value);
        h.n(o.unit.value);
        h.n(o.role);
        h.f(o.charisma);
        h.f(o.tactic_mind);
        h.f(o.lead_skill);
        h.f(o.lead_dist);
        h.n(uint64_t(o.legacy_id));
    }
    h.n(w.command_state.has_value());
    if (w.command_state)
        h.n(command::CommandStateHash(*w.command_state));
    if (!w.magic_casts.empty()) {
        h.text("magic casts");
        h.n(w.magic_casts.size());
        for (const auto &cast : w.magic_casts) {
            h.n(cast.caster.value);
            h.n(cast.target.value);
            h.n(uint8_t(cast.spell));
            h.n(cast.due_tick);
            h.n(cast.ready_tick);
            h.n(uint64_t(cast.last_roll));
            h.n(cast.last_succeeded);
            if (cast.spell > SpellKind::Wither || cast.last_roll_is_resistance) {
                h.n(uint64_t(cast.last_threshold));
                h.n(cast.last_roll_is_resistance);
                h.n(cast.fallen_unit.value);
            }
            if (cast.spell > SpellKind::NatureBear || cast.selected_unit || cast.location != Vec3{} ||
                cast.siege_segment || cast.last_die != 20) {
                h.n(cast.selected_unit.value);
                h.vec(cast.location);
                h.n(cast.siege_segment);
                h.n(uint64_t(cast.last_die));
            }
            if (cast.circle != SpellCircle::None) {
                h.text("spell circle");
                h.n(uint8_t(cast.circle));
                h.vec(cast.circle_origin);
            }
            if (cast.time_option != SpellOption::Default)
                h.n(uint8_t(cast.time_option));
            if (cast.time_rift)
                h.text("time rift");
            if (cast.spell == SpellKind::BookTimeStasis) {
                h.f(cast.time_yaw);
                h.f(cast.time_length_m);
                h.f(cast.time_width_m);
            }
            if (cast.automatic)
                h.text("automatic cast");
            if (cast.power_bonus || cast.range_bonus_m) {
                h.text("spell boost");
                h.n(uint64_t(cast.power_bonus));
                h.f(cast.range_bonus_m);
            }
        }
    }
    if (!w.magic_effects.empty()) {
        h.text("magic effects");
        h.n(w.magic_effects.size());
        for (const auto &effect : w.magic_effects) {
            h.n(effect.caster.value);
            h.n(effect.target.value);
            h.n(uint8_t(effect.spell));
            if (effect.circle != SpellCircle::None) {
                h.text("spell circle");
                h.n(uint8_t(effect.circle));
            }
            if (effect.spell == SpellKind::BookTimeStasis || effect.spell == SpellKind::BookTimeCorridor) {
                h.f(effect.time_yaw);
                h.f(effect.time_length_m);
                h.f(effect.time_width_m);
            }
            if (effect.power_bonus) {
                h.text("spell boost");
                h.n(uint64_t(effect.power_bonus));
            }
            if (effect.next_upkeep_tick) {
                h.text("spell upkeep");
                h.n(effect.next_upkeep_tick);
            }
            if (effect.spell > SpellKind::NatureBear || effect.expires_tick || effect.result ||
                effect.location != Vec3{} || effect.unit) {
                h.n(effect.expires_tick);
                h.n(uint64_t(effect.result));
                h.vec(effect.location);
                h.n(effect.unit.value);
            }
        }
    }
    if (!w.regiment_standards.empty()) {
        h.text("regimental standards");
        h.n(w.regiment_standards.size());
        for (const auto &standard : w.regiment_standards) {
            h.n(standard.original_bearer.value);
            h.n(standard.carrier.value);
            h.n(standard.owner.value);
            h.n(uint64_t(standard.owner_team));
            h.n(standard.capturing_team.has_value());
            if (standard.capturing_team)
                h.n(uint64_t(*standard.capturing_team));
            h.vec(standard.position);
            h.n(standard.pickup_tick);
        }
    }
    return h.h;
}
} // namespace battle
