#include "RegimentStandardRules.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/Magic.h"
#include <limits>
#include <set>

namespace battle {
namespace {
constexpr float PickupReachM = 2.f;
constexpr float LevelToleranceM = .35f;
constexpr Tick DropGraceTicks = 6;
constexpr Tick PlayerReserveTicks = 25;
constexpr Tick AiPickupIntervalTicks = 4;

auto StandardByOriginal(auto &standards, UnitId id) {
    return std::ranges::lower_bound(standards, id, {}, &RegimentStandardState::original_bearer);
}

bool IsLiving(const UnitState *unit) {
    return unit && unit->alive && unit->control != ControlMode::Dead;
}

bool IsPossessed(const World &w, const UnitState *unit) {
    return IsLiving(unit) && unit->id == w.controlled && unit->control == ControlMode::PlayerControlled;
}

const RegimentState *OriginalOwner(const World &w, UnitId bearer) {
    if (!std::ranges::any_of(w.officers, [&](const auto &officer) {
            return officer.unit == bearer && officer.role == 3;
        }))
        return nullptr;
    const auto unit = std::ranges::lower_bound(w.scenario.units, bearer, {}, &UnitSpec::id);
    return unit != w.scenario.units.end() && unit->id == bearer ? FindRegiment(w, unit->regiment) : nullptr;
}

bool CarriesImplicitStandard(const World &w, UnitId actor) {
    const auto entry = StandardByOriginal(w.regiment_standards, actor);
    return (entry == w.regiment_standards.end() || entry->original_bearer != actor) &&
        OriginalOwner(w, actor);
}

bool CanCarry(const World &w, const RegimentStandardState &standard, const UnitState &actor) {
    if (std::ranges::any_of(w.regiment_standards, [&](const auto &item) { return item.carrier == actor.id; }))
        return false;
    return actor.id == standard.original_bearer || !CarriesImplicitStandard(w, actor.id);
}

bool CanPickUp(const World &w, const RegimentStandardState &standard, const UnitState &actor) {
    if (standard.carrier || w.tick < standard.pickup_tick ||
        !IsLiving(&actor) || actor.platform != BattlePlatform::None || actor.time_skiff ||
        actor.jump_started_tick || actor.fortress_descending || IsAirbornePegasus(w, actor) ||
        EffectiveMonsterKind(actor) != MonsterKind::None ||
        Distance(standard.position, actor.pose.position) > PickupReachM ||
        std::abs(standard.position.z - actor.pose.position.z) > LevelToleranceM ||
        !FortressMeleePath(w, standard.position, actor.pose.position) ||
        IsTimeSuspended(w, actor.regiment, actor.id) || IsSiegeEquipmentCrew(w, actor.id))
        return false;
    const auto *formation = FindRegiment(w, actor.regiment);
    if (formation && formation->panic && !IsPossessed(w, &actor))
        return false;
    if (UnitTeam(w, actor) == standard.owner_team && actor.regiment != standard.owner &&
        (!IsPossessed(w, &actor) || !std::ranges::any_of(w.officers, [&](const auto &officer) {
            return officer.unit == actor.id && (officer.role == 1 || officer.role == 2);
        })))
        return false;
    return CanCarry(w, standard, actor);
}

void Emit(World &w, const RegimentStandardState &standard, EventKind kind, UnitId actor, const char *reason) {
    BattleEvent event{{w.next_event_id++}, w.tick + 1, kind, actor, standard.original_bearer,
                      standard.owner, 0.f, reason};
    event.aim_point = standard.position;
    w.events.push_back(std::move(event));
}

void PickUp(World &w, RegimentStandardState &standard, const UnitState &actor) {
    const auto team = UnitTeam(w, actor);
    standard.carrier = actor.id;
    standard.pickup_tick = 0;
    if (team == standard.owner_team) {
        standard.capturing_team.reset();
        Emit(w, standard, EventKind::StandardRecovered, actor.id, "regimental standard recovered");
    } else if (standard.capturing_team != team) {
        standard.capturing_team = team;
        Emit(w, standard, EventKind::StandardCaptured, actor.id, "regimental standard captured");
    }
}

Vec3 DropPoint(const World &w, const UnitState &unit) {
    auto point = unit.pose.position;
    if (unit.jump_started_tick)
        point.z = unit.jump_base_z;
    if (const auto &fort = w.scenario.fortress;
        fort && point.z > fort->center.z && !CanStandOnFortressDeck(w, point))
        point.z = fort->center.z;
    else if (IsAirbornePegasus(w, unit) || unit.time_skiff)
        point.z = 0.f;
    return point;
}
} // namespace

std::span<const RegimentStandardState> RegimentStandards(const World &w) {
    return w.regiment_standards;
}

std::optional<UnitId> NearbyStandardPickup(const World &w, UnitId actor) {
    if (w.regiment_standards.empty() || !actor || actor != w.controlled)
        return {};
    const auto *unit = FindUnit(w, actor);
    if (!IsPossessed(w, unit))
        return {};
    UnitId target;
    float best = std::numeric_limits<float>::max();
    for (const auto &standard : w.regiment_standards) {
        if (!CanPickUp(w, standard, *unit))
            continue;
        const auto distance = Distance(standard.position, unit->pose.position);
        if (distance < best) {
            best = distance;
            target = standard.original_bearer;
        }
    }
    return target ? std::optional{target} : std::nullopt;
}

const UnitState *FriendlyStandardCarrier(const World &w, UnitId original_bearer) {
    const auto it = StandardByOriginal(w.regiment_standards, original_bearer);
    if (it != w.regiment_standards.end() && it->original_bearer == original_bearer) {
        if (it->capturing_team)
            return nullptr;
        const auto *carrier = FindUnit(w, it->carrier);
        return IsLiving(carrier) && UnitTeam(w, *carrier) == it->owner_team ? carrier : nullptr;
    }
    const auto *original = FindUnit(w, original_bearer);
    return IsLiving(original) ? original : nullptr;
}

void DropRegimentStandard(World &w, const UnitState &former_carrier) {
    auto &standards = w.regiment_standards;
    auto it = std::ranges::find(standards, former_carrier.id, &RegimentStandardState::carrier);
    if (it == standards.end()) {
        it = StandardByOriginal(standards, former_carrier.id);
        if (it != standards.end() && it->original_bearer == former_carrier.id)
            return;
        const auto *owner = OriginalOwner(w, former_carrier.id);
        if (!owner)
            return;
        it = standards.insert(it, {former_carrier.id, {}, owner->id, owner->team});
    }
    it->carrier = {};
    it->position = DropPoint(w, former_carrier);
    it->pickup_tick = std::min(w.tick, std::numeric_limits<Tick>::max() - DropGraceTicks) + DropGraceTicks;
    Emit(w, *it, EventKind::StandardDropped, former_carrier.id, "regimental standard dropped");
}

void AdvanceRegimentStandards(World &w) {
    if (w.regiment_standards.empty())
        return;
    const auto *possessed = FindUnit(w, w.controlled);
    for (auto &standard : w.regiment_standards) {
        if (standard.carrier || w.tick < standard.pickup_tick)
            continue;
        const auto elapsed = w.tick - standard.pickup_tick;
        if (elapsed % AiPickupIntervalTicks != 0)
            continue;
        if (const auto &fort = w.scenario.fortress;
            fort && standard.position.z > fort->center.z && !CanStandOnFortressDeck(w, standard.position))
            standard.position.z = fort->center.z;
        if (elapsed < PlayerReserveTicks && IsPossessed(w, possessed) &&
            CanPickUp(w, standard, *possessed))
            continue;
        const UnitState *closest = nullptr;
        float best = PickupReachM * PickupReachM;
        for (const auto &actor : w.units) {
            const auto offset = actor.pose.position - standard.position;
            const auto distance = Dot(offset, offset);
            if (distance > best || (closest && distance == best) || actor.id == w.controlled ||
                actor.control == ControlMode::PlayerControlled || !CanPickUp(w, standard, actor))
                continue;
            best = distance;
            closest = &actor;
        }
        if (closest)
            PickUp(w, standard, *closest);
    }
}

bool ValidStandardPickupCommand(const Command &command) {
    return command.kind != CommandKind::PickUpStandard || (command.unit && command.target);
}

Status PickUpRegimentStandard(World &w, const Command &command) {
    const auto *actor = FindUnit(w, command.unit);
    const auto it = StandardByOriginal(w.regiment_standards, command.target);
    if (!IsPossessed(w, actor) || it == w.regiment_standards.end() || it->original_bearer != command.target ||
        !CanPickUp(w, *it, *actor))
        return Status::InvalidInput;
    PickUp(w, *it, *actor);
    return Status::Ok;
}

bool ValidRegimentStandards(const World &w) {
    UnitId previous;
    std::set<UnitId> carriers;
    for (const auto &standard : w.regiment_standards) {
        const auto *original = FindUnit(w, standard.original_bearer);
        const auto *owner = OriginalOwner(w, standard.original_bearer);
        if (!original || standard.original_bearer <= previous ||
            !owner || standard.owner != owner->id || owner->team != standard.owner_team ||
            !Finite(standard.position) || standard.capturing_team == standard.owner_team)
            return false;
        previous = standard.original_bearer;
        if (standard.carrier) {
            const auto *carrier = FindUnit(w, standard.carrier);
            if (!IsLiving(carrier) || standard.pickup_tick || !carriers.insert(standard.carrier).second ||
                UnitTeam(w, *carrier) != standard.capturing_team.value_or(standard.owner_team) ||
                (carrier->id != original->id && CarriesImplicitStandard(w, carrier->id)))
                return false;
        } else if (!standard.pickup_tick ||
                   (standard.pickup_tick > w.tick && standard.pickup_tick - w.tick > DropGraceTicks))
            return false;
    }
    return true;
}
} // namespace battle
