#include "PersonalCombatRules.h"
#include "LocalMelee.h"
#include "MagicRules.h"
#include "battle/Control.h"
#include "battle/FortressSiege.h"
#include "battle/MagicCircle.h"
#include "battle/Navigation.h"
#include "battle/Terrain.h"

namespace battle {
namespace {
constexpr Tick PerfectParryTicks = 2;
constexpr Tick DodgeTicks = 4;
constexpr Tick DodgeCooldown = 26, ShoveCooldown = 30;
constexpr Tick CryTicks = 80, CryCooldown = 240;
constexpr float DodgeStepM = .225f;
constexpr float StrikeBias = Pi * 2.f / 9.f; // 40 degrees toward the chosen side.

void ClearDodge(PersonalCombatState &state) {
    state.dodge_until = 0;
    state.dodge_direction = {};
}

bool HasActiveWindup(const World &w, const UnitState &unit) {
    return unit.personal_combat.queued_strike.result != PersonalCombatResult::None ||
        std::ranges::any_of(w.attacks, [&](const PendingAttack &a) {
            return a.source == unit.id && !a.projectile && a.due_tick > w.tick;
        });
}

} // namespace

bool EligibleForPersonalCombat(const World &w, const UnitState &unit) {
    if (w.controlled != unit.id || unit.control != ControlMode::PlayerControlled ||
        w.outcome != BattleOutcome::Running || !IsOrdinaryFootCombatant(w, unit) ||
        unit.archer || unit.ranged_attack || unit.ranged_weapon != RangedWeapon::None ||
        IsTimeSuspended(w, unit.regiment, unit.id))
        return false;
    const auto *r = FindRegiment(w, unit.regiment);
    if (r && (r->autonomous_single_figure || r->wall_detachment || r->requires_undead_leadership ||
              IsIntactMagicCircleRegiment(w, *r)))
        return false;
    return std::ranges::any_of(w.officers, [&](const OfficerSpec &officer) {
        return officer.unit == unit.id && (officer.role == 1 || officer.role == 2) &&
            officer.magic_school == MagicSchool::None;
    });
}

namespace {
void Publish(World &w, Tick tick, PersonalCombatResult result, const UnitState &source, UnitId target,
             float amount, std::string reason, EventId cause = {}) {
    auto &event = w.events.emplace_back(BattleEvent{{w.next_event_id++}, tick, EventKind::PersonalCombat,
        source.id, target, source.regiment, amount, std::move(reason)});
    event.personal_result = result;
    event.cause = cause;
}

float BodyRadius(const World &w, const UnitState &unit) {
    const auto *r = FindRegiment(w, unit.regiment);
    const float base = r ? r->formation.body_radius_m : .3f;
    return std::max(base, unit.troop == UnitTroop::Mounted ? .55f : .25f);
}

bool ClearsBodies(const World &w, const UnitState &unit, Vec3 step, float radius) {
    const float step_squared = Dot(step, step);
    for (const auto &other : w.units) {
        if (!other.alive || other.id == unit.id ||
            std::abs(unit.pose.position.z - other.pose.position.z) > 1.2f)
            continue;
        Vec3 offset = other.pose.position - unit.pose.position;
        offset.z = 0.f;
        const float along = std::clamp(Dot(offset, step) / step_squared, 0.f, 1.f);
        const Vec3 nearest = offset - step * along;
        const float clearance = radius + BodyRadius(w, other);
        // Imported ranks can overlap at rest. Allow a move that opens the gap.
        if (Dot(nearest, nearest) + 1e-6f < std::min(clearance * clearance, Dot(offset, offset)))
            return false;
    }
    return true;
}
} // namespace

bool ValidPersonalCombatCommand(const Command &command) {
    if (command.kind != CommandKind::PersonalCombat)
        return true;
    const auto action = command.personal_action;
    if (!command.unit || action > PersonalCombatAction::MaintainGuard ||
        command.personal_side > PersonalCombatSide::Right || !Finite(command.pose) || !Finite(command.velocity) ||
        command.pose.position != Vec3{} ||
        (action != PersonalCombatAction::ReleaseStrike && command.personal_side != PersonalCombatSide::Center) ||
        (command.target && action != PersonalCombatAction::ReleaseStrike && action != PersonalCombatAction::Shove))
        return false;
    if (action == PersonalCombatAction::Dodge)
        return command.velocity.z == 0.f && std::hypot(double(command.velocity.x), double(command.velocity.y)) >= .001;
    return command.velocity == Vec3{};
}

bool IsPersonalCombatMotion(const Command &command) {
    return command.kind == CommandKind::PersonalCombat &&
        (command.personal_action == PersonalCombatAction::Dodge || command.personal_action == PersonalCombatAction::Parry ||
         command.personal_action == PersonalCombatAction::MaintainGuard);
}

bool IsOrdinaryFootCombatant(const World &w, const UnitState &unit) {
    const auto *r = FindRegiment(w, unit.regiment);
    return unit.alive && unit.troop != UnitTroop::Mounted && unit.platform == BattlePlatform::None &&
        !unit.time_skiff && !unit.raiseable_skeleton && EffectiveMonsterKind(unit) == MonsterKind::None &&
        (!r || !r->flight_capable);
}

PersonalCombatStatus InspectPersonalCombat(const World &w, UnitId id) {
    const auto *unit = FindUnit(w, id);
    if (!unit || !unit->alive)
        return {};
    const auto &s = unit->personal_combat;
    PersonalCombatStatus status;
    status.stagger_until = s.stagger_until;
    status.eligible = EligibleForPersonalCombat(w, *unit);
    if (!status.eligible)
        return status;
    status.charging = s.charge_start != 0;
    status.charge_started_tick = status.charging ? s.charge_start - 1 : 0;
    status.heavy_ready = status.charging && w.tick - status.charge_started_tick >= w.MeleeTicks(PersonalChargeThresholdTicks);
    status.strike_ready_tick = std::max(s.strike_ready_tick, unit->ready_tick);
    status.heavy_recovery_until = s.heavy_recovery_until;
    status.parry_until = unit->parry_until;
    status.parry_ready_tick = unit->parry_ready_tick;
    status.perfect_parry_until = s.perfect_parry_until;
    status.counter_until = s.counter_until;
    if (w.tick < s.counter_until)
        if (const auto *target = FindUnit(w, s.counter_target);
            target && target->alive && UnitTeam(w, *target) != UnitTeam(w, *unit))
            status.counter_target = s.counter_target;
    status.dodge_until = s.dodge_until;
    status.dodge_ready_tick = s.dodge_ready_tick;
    status.shove_ready_tick = s.shove_ready_tick;
    status.cry_until = s.cry_until;
    status.cry_ready_tick = s.cry_ready_tick;
    const bool free = !unit->jump_started_tick && w.tick >= s.dodge_until && w.tick >= s.stagger_until &&
        w.tick + 1 >= unit->parry_until && !HasActiveWindup(w, *unit);
    const bool melee_enabled = !(MagicModifiers(w, unit->regiment, id).flags & 1);
    const bool recovered = w.tick >= s.heavy_recovery_until;
    status.can_attack = free && !status.charging && melee_enabled &&
        (status.counter_target || w.tick >= status.strike_ready_tick);
    status.can_parry = free && w.tick >= status.parry_ready_tick;
    status.can_dodge = free && recovered && w.tick >= status.dodge_ready_tick &&
        MagicMovementMultiplier(w, unit->regiment, id) > 0.f;
    status.can_shove = free && recovered && melee_enabled && w.tick >= status.shove_ready_tick;
    status.can_cry = free && w.tick >= status.cry_ready_tick;
    return status;
}

void InterruptPersonalCombat(World &w, UnitState &unit) {
    auto &s = unit.personal_combat;
    s.charge_start = 0;
    s.queued_strike = {};
    s.counter_target = {};
    s.counter_until = 0;
    s.cry_until = 0;
    ClearDodge(s);
    if (s.perfect_parry_until) {
        unit.parry_until = 0;
        unit.parry_yaw = 0.f;
        s.perfect_parry_until = 0;
    }
    if (s.strike_ready_tick)
        std::erase_if(w.attacks, [&](const PendingAttack &a) { return a.source == unit.id && IsPersonalStrike(a.personal_result); });
}

void StaggerPersonalCombat(World &w, UnitState &target, UnitId source, Tick result_tick, Tick duration, EventId cause) {
    if (!IsOrdinaryFootCombatant(w, target) || target.jump_started_tick ||
        IsTimeSuspended(w, target.regiment, target.id) || target.personal_combat.stagger_until > result_tick)
        return;
    InterruptPersonalCombat(w, target);
    target.personal_combat.stagger_until = result_tick + duration;
    std::erase_if(w.attacks, [&](const PendingAttack &a) { return a.source == target.id && !a.projectile; });
    if (const auto *officer = FindUnit(w, source))
        Publish(w, result_tick, PersonalCombatResult::Stagger, *officer, target.id, float(duration), "staggered", cause);
}

Status ApplyPersonalCombatCommand(World &w, UnitState &unit, const Command &command) {
    if (!ValidPersonalCombatCommand(command))
        return Status::InvalidInput;
    auto &s = unit.personal_combat;
    if (command.personal_action == PersonalCombatAction::CancelStrike) {
        s.charge_start = 0;
        return Status::Ok;
    }
    if (command.personal_action == PersonalCombatAction::MaintainGuard) {
        // The original perfect deadline also identifies a personal guard after its perfect window.
        // At the last boundary, commands run before parry expiry for the upcoming result tick.
        if (!s.perfect_parry_until || unit.parry_until <= w.tick ||
            unit.jump_started_tick || s.dodge_until > w.tick || s.stagger_until > w.tick ||
            s.charge_start || s.queued_strike.result != PersonalCombatResult::None)
            return Status::Ok;
        if (!EligibleForPersonalCombat(w, unit))
            return Status::Conflict;
        unit.parry_until = std::max(unit.parry_until, w.tick + 2);
        unit.parry_ready_tick = std::max(unit.parry_ready_tick, unit.parry_until);
        unit.parry_yaw = std::remainder(command.pose.yaw, 2 * Pi);
        return Status::Ok;
    }
    const auto status = InspectPersonalCombat(w, unit.id);
    if (!status.eligible)
        return Status::Conflict;
    switch (command.personal_action) {
    case PersonalCombatAction::BeginStrike:
        if (!status.can_attack)
            return Status::Conflict;
        unit.attack_target = {};
        s.charge_start = w.tick + 1;
        return Status::Ok;
    case PersonalCombatAction::ReleaseStrike: {
        if (!status.charging)
            return Status::Conflict;
        s.charge_start = 0;
        const auto ready = InspectPersonalCombat(w, unit.id);
        if (!ready.can_attack)
            return Status::Conflict;
        auto &strike = s.queued_strike;
        strike.result = ready.counter_target ? PersonalCombatResult::CounterStrike :
            status.heavy_ready ? PersonalCombatResult::HeavyStrike : PersonalCombatResult::LightStrike;
        strike.side = command.personal_side;
        const float bias = strike.side == PersonalCombatSide::Left ? -StrikeBias :
            strike.side == PersonalCombatSide::Right ? StrikeBias : 0.f;
        strike.aim_yaw = std::remainder(std::remainder(command.pose.yaw, 2 * Pi) + bias, 2 * Pi);
        strike.target = ready.counter_target ? ready.counter_target : command.target;
        if (ready.counter_target) {
            s.counter_target = {};
            s.counter_until = 0;
        }
        return Status::Ok;
    }
    case PersonalCombatAction::Parry:
        if (!status.can_parry)
            return Status::Conflict;
        if (ApplyControlCommand(w, {.kind = CommandKind::ParryControlledUnit, .unit = unit.id, .pose = command.pose})
                != Status::Ok)
            return Status::Conflict;
        unit.attack_target = {};
        s.charge_start = 0;
        s.perfect_parry_until = w.tick + 1 + PerfectParryTicks;
        return Status::Ok;
    case PersonalCombatAction::Dodge: {
        if (!status.can_dodge)
            return Status::Conflict;
        unit.attack_target = {};
        const double magnitude = std::hypot(double(command.velocity.x), double(command.velocity.y));
        s.dodge_direction = {float(command.velocity.x / magnitude), float(command.velocity.y / magnitude), 0.f};
        s.dodge_until = w.tick + DodgeTicks;
        s.dodge_ready_tick = w.tick + DodgeCooldown;
        s.charge_start = 0;
        return Status::Ok;
    }
    case PersonalCombatAction::Shove: {
        if (!status.can_shove)
            return Status::Conflict;
        unit.attack_target = {};
        s.charge_start = 0;
        s.shove_ready_tick = w.tick + ShoveCooldown;
        const auto target = SelectPersonalCombatShoveTarget(w, unit, command.target, command.pose.yaw);
        if (auto *opponent = FindUnit(w, target)) {
            const EventId cause{w.next_event_id};
            Publish(w, w.tick + 1, PersonalCombatResult::Shove, unit, target, 0.f, "shoved");
            StaggerPersonalCombat(w, *opponent, unit.id, w.tick + 1, PersonalShoveStaggerTicks, cause);
        }
        return Status::Ok;
    }
    case PersonalCombatAction::BattleCry:
        if (!status.can_cry)
            return Status::Conflict;
        unit.attack_target = {};
        s.cry_until = w.tick + CryTicks;
        s.cry_ready_tick = w.tick + CryCooldown;
        Publish(w, w.tick + 1, PersonalCombatResult::BattleCry, unit, {}, PersonalCryPower - 1.f, "personal battle cry");
        return Status::Ok;
    default:
        return Status::InvalidInput;
    }
}

bool AdvancePersonalDodge(World &w, UnitState &unit) {
    auto &s = unit.personal_combat;
    if (s.dodge_until <= w.tick)
        return false;
    const float mobility = std::clamp(MagicMovementMultiplier(w, unit.regiment, unit.id), 0.f, 1.f);
    const float max_step = DodgeStepM * mobility;
    if (max_step <= 0.f) {
        ClearDodge(s);
        return true;
    }
    const float radius = BodyRadius(w, unit);
    const Vec3 from = unit.pose.position;
    Vec3 step = s.dodge_direction * max_step;
    Vec3 to = from + step;
    const bool on_deck = FortressDeckMeleePath(w, from, from);
    float limit = on_deck ? float(FortressDeckMeleePath(w, from, to)) : UnitTerrainLimit(w, from, to, radius);
    if (w.scenario.field_bounds) {
        const auto inset = TerrainFieldInset(*w.scenario.field_bounds, 0.f, radius, radius);
        to.x = std::clamp(to.x, -inset.x, inset.x);
        to.y = std::clamp(to.y, -inset.y, inset.y);
    }
    step = to - from;
    if (w.scenario.hill)
        limit = std::min(limit, HillUphillSpeedMultiplier(*w.scenario.hill, from, to, unit.troop, DodgeStepM / .05f));
    if (!w.magic_effects.empty())
        limit = std::min(limit, FireWallMovementLimit(w, unit.pose, {to, unit.pose.yaw}, {2.f * radius, 2.f * radius}));
    step = step * limit;
    const float moved = Length(step);
    if (moved <= .0001f || moved > max_step + .00001f || !ClearsBodies(w, unit, step, radius)) {
        ClearDodge(s);
        return true;
    }
    unit.pose.position = from + step;
    if (s.dodge_until == w.tick + DodgeTicks)
        Publish(w, w.tick + 1, PersonalCombatResult::Dodge, unit, {}, moved, "dodged");
    if (s.dodge_until == w.tick + 1)
        ClearDodge(s);
    return true;
}
} // namespace battle
