#include "Heroism.h"
#include "RegimentDiscipline.h"
#include "RegimentStandardRules.h"
#include "MagicRules.h"
#include "FieldCombat.h"
#include "Fortress.h"
#include "LocalMelee.h"
#include "OfficerPresence.h"
#include "Routing.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "PersonalCombatRules.h"
#include "OfficerOrderRules.h"
#include "battle/Formation.h"
#include "battle/MarchMission.h"
#include "battle/Officers.h"
#include "battle/PersonalContribution.h"
#include <array>
#include <limits>
#include <set>

namespace battle {
namespace {
constexpr float TickSeconds = .05f;
constexpr float PanicThreshold = .22f;
constexpr float DisorderThreshold = .56f;
constexpr float ReformThreshold = .76f;
// At 20 Hz a two-second window takes the place of the tabletop turn's
// shooting and melee resolution. Discrete shocks are tested once per window.
constexpr Tick DisciplineWindowTicks = 40;
constexpr Tick DirectionalMeleeShockInterval = 1200;
constexpr uint8_t FrontAttack = 1, RearAttack = 2;

struct DirectionalContact {
    UnitId source{}, target{};
    size_t event_index{};
};

struct Pressure {
    float morale{}, cohesion{}, cavalry_disruption{};
    unsigned casualties{}, ranged_losses{}, melee_losses{}, melee_kills{}, artillery_shots{}, standards_captured{};
    bool melee_hit{}, commander_lost{}, army_commander_lost{};
    AttackAspect melee_shock{AttackAspect::Front};
    std::optional<size_t> directional_hit;
    std::array<std::array<DirectionalContact, 3>, 3> directional_contacts{}; // Left, right, rear.
    uint8_t melee_aspects{};
    size_t retreat_size{};
    Vec3 escape{};
};

void CollectDirectionalContact(const RegimentState &defending, const RegimentState *attacking,
                               const UnitState &attacker, const UnitState &target, const BattleEvent &hit,
                               size_t event_index, Pressure &pressure) {
    if (defending.initial_count <= 3 || IsElephant(attacker.platform) || IsElephant(target.platform)) {
        pressure.directional_hit = event_index;
        return;
    }
    const auto forward = Forward(defending.pose.yaw);
    const auto right = Right(defending.pose.yaw);
    const auto individual = attacker.pose.position - defending.pose.position;
    const bool rear = hit.aspect == AttackAspect::Rear;
    if (attacking && attacking->units.size() >= 3) {
        // A formation already beyond a face can deliver shock as its first blow lands.
        const auto shape = Footprint(defending);
        const auto approach = attacking->pose.position - defending.pose.position;
        const float depth = Dot(approach, forward);
        const float side = Dot(approach, right);
        if (rear ? depth < -.5f * shape.depth_m && std::abs(side) <= .5f * shape.width_m
                 : std::abs(side) > .5f * shape.width_m &&
                   side * Dot(individual, right) > 0.f &&
                   std::abs(depth) <= .5f * shape.depth_m + defending.formation.spacing_m * .5f) {
            pressure.directional_hit = event_index;
            return;
        }
    }
    // A wing can turn the line without its regiment's center ever leaving the front.
    // Require separate attackers and targets on one face in the same resolution tick.
    const size_t flank = Dot(individual, right) > 0.f ? 1 : 0;
    auto &contacts = pressure.directional_contacts[rear ? 2 : flank];
    for (auto &contact : contacts) {
        if (contact.source == hit.source || contact.target == hit.target)
            return;
        if (!contact.source) {
            contact = {hit.source, hit.target, event_index};
            if (&contact == &contacts.back())
                pressure.directional_hit = contacts.front().event_index;
            return;
        }
    }
}

void CollectImpact(const World &world, std::vector<Pressure> &pressures) {
    const auto presence = GetOfficerPresence(world);
    std::set<std::pair<RegimentId, EventId>> artillery_impacts;
    for (const auto &event : world.events) {
        if (event.kind == EventKind::StandardCaptured) {
            if (const auto *regiment = FindRegiment(world, event.regiment))
                ++pressures[regiment - world.regiments.data()].standards_captured;
            continue;
        }
        if (event.kind == EventKind::CavalryImpact && event.amount > 0.f) {
            const auto *attacker = FindUnit(world, event.source);
            const auto *defending = FindRegiment(world, event.regiment);
            const auto *target = FindUnit(world, event.target);
            if (attacker && defending && target && UnitTeam(world, *attacker) != defending->team) {
                auto &pressure = pressures[defending - world.regiments.data()];
                const bool elephant = IsElephant(attacker->platform);
                if (elephant || attacker->troop == UnitTroop::Mounted ||
                    attacker->platform == BattlePlatform::ScythedChariot) {
                    // Impacts disturb the files they reach. A blow on the narrow side
                    // hits a larger share of the exposed line than the same frontal blow.
                    const size_t positions = defending->slots.empty() ? defending->units.size()
                                                                    : defending->slots.size();
                    const size_t width = std::min<size_t>(defending->formation.columns, positions);
                    const size_t depth = (positions + defending->formation.columns - 1) /
                                         defending->formation.columns;
                    const auto exposed = std::max<size_t>(1, event.aspect == AttackAspect::Flank
                                                               ? depth : width);
                    const auto &original = world.scenario.units[target - world.units.data()];
                    const float force = std::min(1.f, event.amount / original.health);
                    const bool resisted = defending->formation.shape == FormationShape::Square &&
                        (attacker->platform == BattlePlatform::None || elephant)
                        ? event.reason.starts_with(CavalryImpactAbsorbedBySquare)
                        : defending->braced && event.aspect == AttackAspect::Front;
                    const float resistance = resisted ? .25f : 1.f;
                    if (elephant) {
                        const float frontage = std::min(1.f, 3.f / float(exposed));
                        const float shock = (.7f + .3f * force) * frontage * resistance;
                        pressure.cavalry_disruption += .30f * shock;
                        pressure.cohesion += .27f * shock;
                        pressure.morale += (attacker->platform == BattlePlatform::AfricanElephant ? .23f : .15f) * shock;
                    } else {
                        const auto *formation = FindRegiment(world, attacker->regiment);
                        // The following ranks of a formed wedge carry the shock into the line.
                        const float shock = !resisted && formation && IsFormedHeavyWedge(*formation, *attacker)
                            ? 2.45f : 1.35f;
                        pressure.cavalry_disruption += shock * force * resistance / float(exposed);
                    }
                }
            }
        }
        if (event.kind != EventKind::Died && (event.kind != EventKind::Hit || event.amount <= 0.f))
            continue;
        const auto *regiment = FindRegiment(world, event.regiment);
        if (!regiment || !regiment->initial_count)
            continue;
        auto &pressure = pressures[regiment - world.regiments.data()];
        const float share = 1.f / float(regiment->initial_count);
        if (const auto *attacker = FindUnit(world, event.source);
            attacker && UnitTeam(world, *attacker) != regiment->team) {
            if (event.kind == EventKind::Hit && event.projectile &&
                attacker->platform == BattlePlatform::FieldGun &&
                artillery_impacts.emplace(regiment->id, event.cause ? event.cause : event.id).second)
                ++pressure.artillery_shots;
            auto away = regiment->pose.position - attacker->pose.position;
            away.z = 0.f;
            const float length = Length(away);
            if (length > .01f)
                pressure.escape = pressure.escape + away * (1.f / length);
        }
        if (event.kind == EventKind::Died) {
            ++pressure.casualties;
            if (event.projectile)
                ++pressure.ranged_losses;
            else {
                ++pressure.melee_losses;
                if (const auto *attacker = FindUnit(world, event.source)) {
                    if (const auto *source = FindRegiment(world, attacker->regiment);
                        source && source->team != regiment->team)
                        ++pressures[source - world.regiments.data()].melee_kills;
                }
            }
            pressure.morale += share * 1.25f;
            pressure.cohesion += share * .85f;
            continue;
        }
        const auto *target = FindUnit(world, event.target);
        if (!target)
            continue;
        // The scenario and live rosters have the same sorted IDs, including fallen units.
        const auto &original = world.scenario.units[target - world.units.data()];
        const float force = std::min(1.f, event.amount / original.health) * share;
        if (event.projectile) {
            pressure.morale += force * .45f;
            pressure.cohesion += force * .25f;
        } else {
            const auto *attacker = FindUnit(world, event.source);
            const auto *attacking = attacker ? FindRegiment(world, attacker->regiment) : nullptr;
            float assault_scale = 1.f;
            if (presence.ahead > 0.f && attacking && attacking->id == presence.regiment &&
                attacking->team != regiment->team && AllowsPresenceAssault(*attacking) &&
                regiment->flight_altitude == FlightAltitude::Ground &&
                attacker->control == ControlMode::FormationControlled && !attacker->skirmisher &&
                !attacker->skirmisher_returning &&
                event.reason.starts_with("melee hit") &&
                Dot(Forward(attacking->pose.yaw), target->pose.position - attacking->pose.position) > 0.f)
                assault_scale += presence.MeleePressure();
            if (attacking && HasOfficerOrder(world, *attacking, OfficerOrderAction::Advance) &&
                attacking->team != regiment->team && !attacking->panic &&
                attacker->control == ControlMode::FormationControlled && !attacker->skirmisher &&
                !attacker->skirmisher_returning && regiment->flight_altitude == FlightAltitude::Ground &&
                Dot(Forward(attacking->pose.yaw), target->pose.position - attacking->pose.position) > 0.f)
                assault_scale += .20f;
            pressure.morale += force * .42f * assault_scale;
            pressure.cohesion += force * .38f * assault_scale;
            if (!attacker || UnitTeam(world, *attacker) == regiment->team)
                continue;
            if (attacker->bansrot != BansrotProfile::None)
                pressure.morale += .6f * share;
            pressure.melee_hit = true;
            if (regiment->flight_altitude != FlightAltitude::Ground ||
                (attacking && attacking->flight_altitude != FlightAltitude::Ground))
                continue;
            if (event.aspect == AttackAspect::Front || event.aspect == AttackAspect::Rear)
                pressure.melee_aspects |= event.aspect == AttackAspect::Front ? FrontAttack : RearAttack;
            // A file passing out of reach can land an ordinary strike while its
            // regiment continues marching away. That is not a new flank assault.
            const bool passing_strike = attacking && !attacking->melee_engaged && !regiment->melee_engaged &&
                attacking->order && attacking->order->status == OrderStatus::Active &&
                attacking->order->type == OrderType::MoveTo &&
                Dot(Forward(attacking->pose.yaw), target->pose.position - attacker->pose.position) < 0.f;
            if (!pressure.directional_hit && event.aspect != AttackAspect::Front &&
                !passing_strike && !event.reason.starts_with("cavalry impact"))
                CollectDirectionalContact(*regiment, attacking, *attacker, *target, event,
                                          size_t(&event - world.events.data()), pressure);
        }
    }
    for (const auto &event : world.events) {
        if (event.kind != EventKind::Died)
            continue;
        const auto officer = std::ranges::find(world.officers, event.target, &OfficerSpec::unit);
        if (officer == world.officers.end())
            continue;
        if (world.command_state) {
            for (const auto &node : world.command_state->hierarchy.nodes) {
                if (node.commander != officer->id)
                    continue;
                if (node.level == command::Level::Army) {
                    for (size_t i = 0; i < world.regiments.size(); ++i)
                        pressures[i].army_commander_lost |= world.regiments[i].team == node.team;
                } else if (node.level == command::Level::Regiment) {
                    if (const auto *regiment = FindRegiment(world, node.regiment))
                        pressures[regiment - world.regiments.data()].commander_lost = true;
                }
            }
        } else if (officer->role == 1 || officer->role == 2) {
            if (const auto *regiment = FindRegiment(world, event.regiment))
                pressures[regiment - world.regiments.data()].commander_lost = true;
        }
    }
}

void ApplyDirectionalMeleeShock(World &world, RegimentState &regiment, Pressure &pressure,
                                const LocalMelee *observed_contact, std::optional<LocalMelee> &legacy_contact) {
    auto &contact = regiment.melee_shock_contact_tick;
    auto &previous_shock = regiment.last_melee_shock_tick;
    if (contact && !observed_contact &&
        (regiment.contact_end_tick >= contact || regiment.melee_contact_since > contact))
        contact = 0;
    if (contact && !pressure.melee_hit && !regiment.melee_engaged) {
        if (!observed_contact && !world.scenario.rules.local_melee && !legacy_contact)
            legacy_contact.emplace(world, TickSeconds);
        const auto *melee = observed_contact ? observed_contact : legacy_contact ? &*legacy_contact : nullptr;
        if (!melee || !melee->InMeleeContact(regiment))
            contact = 0;
    }

    if (contact || !pressure.directional_hit || regiment.panic || regiment.requires_undead_leadership)
        return;

    contact = world.tick + 1;
    if (previous_shock && contact - previous_shock < DirectionalMeleeShockInterval)
        return;

    previous_shock = contact;
    const auto &hit = world.events[*pressure.directional_hit];
    pressure.melee_shock = hit.aspect;
    const auto *target = FindUnit(world, hit.target);
    const auto &original = world.scenario.units[target - world.units.data()];
    const float force = std::min(1.f, hit.amount / original.health) / float(regiment.initial_count);
    const bool rear = hit.aspect == AttackAspect::Rear;
    pressure.morale += force * (rear ? 1.13f : .48f);
    pressure.cohesion += force * (rear ? .82f : .57f);
    BattleEvent shock{{world.next_event_id++}, contact, EventKind::DirectionalMeleeShock,
                      hit.source, hit.target, regiment.id, hit.amount,
                      rear ? "melee shock: rear" : "melee shock: flank"};
    shock.cause = hit.id;
    shock.aspect = hit.aspect;
    world.events.push_back(std::move(shock));
}

void CollectRetreats(const World &world, std::vector<Pressure> &pressures) {
    for (const auto &retreating : world.regiments) {
        if (retreating.units.empty() ||
            !retreating.panic ||
            retreating.individual_routing ||
            Distance(retreating.pose.position, RegimentRallyPoint(world, retreating)) <=
                world.scenario.rules.rally_tolerance_m)
            continue;
        auto footprint = Footprint(retreating);
        // Soldiers can brush past allies at the edge of a formation's reserved route.
        const float margin = retreating.formation.spacing_m * .65f;
        footprint.width_m += margin;
        footprint.depth_m += margin;
        for (size_t i = 0; i < world.regiments.size(); ++i) {
            const auto &ally = world.regiments[i];
            if (ally.id != retreating.id && ally.team == retreating.team && !ally.units.empty() &&
                RectanglesOverlap(retreating.pose, footprint, ally.pose, Footprint(ally)))
                pressures[i].retreat_size = std::max(pressures[i].retreat_size, retreating.units.size());
        }
    }
}

bool FormedFootSoldier(const UnitState &unit) {
    return unit.alive && unit.control == ControlMode::FormationControlled &&
           unit.troop != UnitTroop::Mounted && unit.platform == BattlePlatform::None &&
           !unit.skirmisher && !unit.skirmisher_returning;
}

bool ColumnInsideLine(const World &world, const RegimentState &line) {
    const bool open = line.formation.shape == FormationShape::OpenOrder;
    if (!world.scenario.rules.linear_infantry || !world.scenario.rules.local_melee ||
        (!open && !IsLinearFiringLine(line)) || !line.melee_engaged || line.panic)
        return false;
    const auto *column = FindRegiment(world, line.melee_opponent);
    if (!column || column->team == line.team || column->panic || column->loose_skirmish ||
        column->formation.shape != FormationShape::Rectangle ||
        column->units.size() / column->formation.columns < 3)
        return false;

    const auto forward = Forward(line.pose.yaw);
    const auto right = Right(line.pose.yaw);
    if (Dot(forward, Forward(column->pose.yaw)) > -.5f)
        return false;
    const float spacing = open ? OpenOrderSlotSpacing(line.formation) : line.formation.spacing_m;
    const auto size = Footprint(line);
    const float front = size.depth_m * .5f - line.formation.body_radius_m;
    const float clearance = line.formation.body_radius_m + column->formation.body_radius_m + .04f;

    struct File { float lateral, depth; };
    std::vector<File> frontage;
    for (const auto id : line.units) {
        const auto &unit = *FindUnit(world, id);
        if (!FormedFootSoldier(unit) || unit.slot_index >= line.formation.columns)
            continue;
        const auto offset = unit.pose.position - line.pose.position;
        const float depth = Dot(offset, forward);
        if (std::abs(depth - front) <= spacing)
            frontage.push_back({Dot(offset, right), depth});
    }
    if (frontage.size() < 2)
        return false;
    std::ranges::sort(frontage, {}, &File::lateral);

    const float column_spacing = column->formation.spacing_m;
    for (const auto id : column->units) {
        const auto &unit = *FindUnit(world, id);
        if (!FormedFootSoldier(unit) || !IsFormationFrontRank(*column, unit))
            continue;
        const auto offset = unit.pose.position - line.pose.position;
        const float depth = Dot(offset, forward);
        if (depth < -size.depth_m * .5f - spacing || depth > front + spacing)
            continue;
        const float lateral = Dot(offset, right);
        const auto next = std::ranges::upper_bound(frontage, lateral, {}, &File::lateral);
        if (next == frontage.begin() || next == frontage.end())
            continue; // An advance around the end of the line is a flank, not a breach.
        const auto &left = *(next - 1);
        const auto &right_file = *next;
        if (lateral - left.lateral < clearance || right_file.lateral - lateral < clearance)
            continue;
        const float crossing = std::lerp(left.depth, right_file.depth,
            (lateral - left.lateral) / (right_file.lateral - left.lateral));
        if (depth > crossing - .3f * spacing)
            continue;
        if (std::ranges::any_of(column->units, [&](UnitId support_id) {
            const auto &support = *FindUnit(world, support_id);
            if (!FormedFootSoldier(support) || IsFormationFrontRank(*column, support))
                return false;
            const auto delta = support.pose.position - unit.pose.position;
            const float distance = Dot(delta, forward);
            return distance >= crossing - depth && distance <= 2.5f * column_spacing &&
                   std::abs(Dot(delta, right)) <= column_spacing &&
                   UnitTerrainLimit(world, unit.pose.position, support.pose.position, .002f) >= 1.f;
        }))
            return true;
    }
    return false;
}

void Emit(World &world, const RegimentState &regiment, std::string reason,
          EventKind kind = EventKind::OrderChanged, UnitId target = {}) {
    world.events.push_back({{world.next_event_id++},
                            world.tick + 1,
                            kind,
                            {},
                            target,
                            regiment.id,
                            0,
                            std::move(reason)});
    ++world.combat_events;
}

void ClearManeuver(RegimentState &regiment) {
    regiment.fortress_transit.reset();
    regiment.route.clear();
    regiment.waypoint = 0;
    regiment.retreat_waypoint.reset();
    regiment.decision_tick = 0;
    regiment.decision_until = 0;
    regiment.ai_target = {};
}

void LeaveBattlefield(World &world, UnitId id) {
    if (auto *unit = FindUnit(world, id)) {
        if (unit->personal_combat != PersonalCombatState{})
            InterruptPersonalCombat(world, *unit);
        unit->health = 0.f;
        unit->alive = false;
        unit->control = ControlMode::Dead;
        unit->dagger_drawn = unit->skirmisher = unit->skirmisher_returning = unit->bypassing = false;
        unit->contact_travel = {};
        unit->rout_waypoint = 0;
        if (unit->jump_started_tick || unit->parry_ready_tick || unit->personal_combat != PersonalCombatState{})
            ClearPersonalActions(*unit);
        DropRegimentStandard(world, *unit);
    }
    if (world.controlled == id) {
        ClearRegimentFollowing(world, id);
        world.controlled = {};
    }
}

void RemoveRoutedRegiment(World &world, RegimentState &regiment, const char *reason, bool leave_corpses = false) {
    ClearRegimentFollowing(world, regiment.following_officer);
    for (const auto id : regiment.units) {
        if (leave_corpses) {
            auto &unit = *FindUnit(world, id);
            RecordMagicCasualty(world, {}, unit);
            Emit(world, regiment, "unit died", EventKind::Died, id);
            DropFallenSiegeTowerOccupant(world, unit);
        }
        LeaveBattlefield(world, id);
    }
    regiment.units.clear();
    regiment.slots.clear();
    regiment.ranged_gap_since = 0;
    regiment.order.reset();
    regiment.pursuit_target = {};
    regiment.individual_routing = regiment.rout_to_rally = false;
    regiment.rout_progress_tick = 0;
    ClearManeuver(regiment);
    command::WakeCommandForPanicChange(world, regiment.id);
    Emit(world, regiment, reason);
}

bool ReachedFieldEdge(const World &world, const RegimentState &regiment) {
    if (!world.scenario.field_bounds)
        return false;
    const auto shape = Footprint(regiment);
    const auto limit = TerrainFieldInset(*world.scenario.field_bounds, regiment.pose.yaw,
                                        shape.depth_m * .5f, shape.width_m * .5f);
    constexpr float Tolerance = .01f;
    return std::abs(regiment.pose.position.x) >= limit.x - Tolerance ||
           std::abs(regiment.pose.position.y) >= limit.y - Tolerance;
}

bool RallyAreaClear(const World &world, const RegimentState &regiment) {
    const auto &rules = world.scenario.rules;
    if (regiment.cannot_rally || !regiment.order || regiment.order->type != OrderType::Rally ||
        regiment.order->status != OrderStatus::Active)
        return false;
    Vec3 center = regiment.pose.position;
    if (regiment.individual_routing) {
        if (!regiment.rout_to_rally || regiment.route.empty() ||
            std::ranges::any_of(regiment.units, [&](UnitId id) {
                const auto &unit = *FindUnit(world, id);
                return unit.control != ControlMode::PlayerControlled &&
                    (unit.rout_waypoint < regiment.route.size() ||
                     Distance(unit.pose.position, unit.slot.position) > RallySlotArrivalM);
            }))
            return false;
        // Flank casualties shift the live centroid away from the rally point
        // even after every survivor reaches their assigned slot.
        center = regiment.route.back().position;
    }
    if (Distance(center, RegimentRallyPoint(world, regiment)) > rules.rally_tolerance_m)
        return false;
    if (std::any_of(world.regiments.begin(), world.regiments.end(), [&](const auto &enemy) {
            return enemy.pursuit_target == regiment.id && !enemy.units.empty() && !enemy.panic;
        }))
        return false;
    const bool fortress_rally = world.scenario.fortress && regiment.team == world.scenario.fortress->defending_team &&
        std::ranges::any_of(MarchFortressRallyFlags(*world.scenario.fortress),
            [&](Vec3 point) { return point == RegimentRallyPoint(world, regiment); });
    if (fortress_rally && !GetStaffEffects(world, regiment).has_leadership)
        return false;
    return std::none_of(world.units.begin(), world.units.end(), [&](const auto &unit) {
        return unit.alive && UnitTeam(world, unit) != regiment.team &&
               Distance(unit.pose.position, center) < rules.rally_safe_radius_m &&
               (!fortress_rally || FortressMeleePath(world, unit.pose.position, center));
    });
}

void UpdateRegiment(World &world, RegimentState &regiment, const Pressure &pressure,
                    PersonalContribution *contribution) {
    const auto staff = GetStaffEffects(world, regiment);
    if (regiment.requires_undead_leadership && !staff.has_leadership) {
        RemoveRoutedRegiment(world, regiment, "undead: disintegrated without leadership", true);
        return;
    }
    if (regiment.requires_undead_leadership) {
        regiment.morale = 1.f;
        regiment.panic = regiment.cannot_rally = false;
        regiment.individual_routing = regiment.rout_to_rally = false;
        if (!world.scenario.rules.regiment_tactics)
            return;
    }
    const auto count = regiment.units.size();
    const bool bansrot = IsBansrotRegiment(world, regiment);
    const auto presence = GetOfficerPresence(world, regiment.id);
    const bool voice_hold = HasOfficerOrder(world, regiment, OfficerOrderAction::HoldFormation);
    const bool stand_fast = HasOfficerOrder(world, regiment, OfficerOrderAction::StandFast);
    if (stand_fast)
        regiment.fatigue = std::min(1.f, regiment.fatigue + .045f * TickSeconds);
    const bool open = regiment.formation.shape == FormationShape::OpenOrder;
    const bool inside_line = ColumnInsideLine(world, regiment);
    const bool new_breach = inside_line && world.tick >= regiment.breach_rearm_tick;
    if (inside_line)
        regiment.breach_rearm_tick = std::min(world.tick, std::numeric_limits<Tick>::max() - DisciplineWindowTicks) +
                                     DisciplineWindowTicks;
    else if (world.tick >= regiment.breach_rearm_tick)
        regiment.breach_rearm_tick = 0;
    const float steadiness = open ? 1.f : 1.f - .15f * staff.leadership - .2f * staff.standard;
    const bool retreat_through = pressure.retreat_size >= count;
    const float disruption = retreat_through ? .35f * TickSeconds : 0.f;
    const float cavalry_disruption = std::min(.55f, pressure.cavalry_disruption);
    const float front_steadiness = (1.f - presence.MoraleSteadiness()) * (voice_hold ? .8f : 1.f);
    const float bansrot_steadiness = bansrot ? .25f : 1.f;
    regiment.morale = regiment.requires_undead_leadership ? 1.f : std::max(0.f, regiment.morale -
        (pressure.morale + disruption * .4f + cavalry_disruption * .55f) * steadiness * front_steadiness *
            bansrot_steadiness - (new_breach ? .30f * bansrot_steadiness : 0.f));
    const float shell_shock = std::min(4u, pressure.artillery_shots) * .06f;
    regiment.cohesion = std::max(0.f, regiment.cohesion - pressure.cohesion * (voice_hold ? .7f : 1.f) -
                                     disruption - shell_shock - cavalry_disruption - (new_breach ? .48f : 0.f));
    regiment.artillery_pressure = std::min(1.f, std::max(0.f, regiment.artillery_pressure - .25f * TickSeconds) +
                                               std::min(4u, pressure.artillery_shots) * .24f);
    const float panic_fraction = open ? world.scenario.rules.panic_fraction : staff.panic_fraction;
    const bool fresh_attrition =
        pressure.casualties &&
        double(count) < double(regiment.initial_count) * double(panic_fraction);
    if (!regiment.discipline_window_until) {
        regiment.discipline_window_until = world.tick + DisciplineWindowTicks;
        regiment.discipline_window_count = count + pressure.casualties;
    }
    regiment.ranged_losses += pressure.ranged_losses;
    regiment.melee_losses += pressure.melee_losses;
    regiment.melee_kills += pressure.melee_kills;
    regiment.melee_attack_aspects |= pressure.melee_aspects;
    const bool encircled = regiment.melee_attack_aspects == (FrontAttack | RearAttack) &&
                            (pressure.melee_aspects || regiment.melee_engaged);
    const float leadership_resolve = open ? 0.f : .15f * staff.leadership + .05f * staff.standard;
    const float morale = std::max(0.f, regiment.morale - MagicMoralePenalty(world, regiment.id));
    const float resolve = std::clamp(.65f + .15f * (morale - 1.f) + leadership_resolve, 0.f, .95f);
    bool fails = false;
    std::string_view cause;
    const float panic_resistance = presence.PanicResistance() + (voice_hold ? .15f : 0.f) +
                                   (stand_fast ? .40f : 0.f);
    const bool can_credit = contribution && contribution->controlled &&
        world.controlled == contribution->controlled && !regiment.panic;
    const bool player_order = can_credit && regiment.officer_order.issuer == contribution->controlled;
    const float resistance_without_player = player_order ? 0.f :
        (voice_hold ? .15f : 0.f) + (stand_fast ? .40f : 0.f);
    bool prevented_rout = false;
    const auto check = [&](bool incident, float penalty, uint64_t salt, std::string_view reason,
                           bool can_resist = true) {
        if (regiment.requires_undead_leadership || bansrot || !incident)
            return false;
        const float probability = resolve - penalty;
        if (!DisciplineTest(world, regiment, probability, salt, can_resist ? panic_resistance : 0.f)) {
            fails = true;
            cause = reason;
            return true;
        }
        // The same seed, tick, regiment and salt reproduce this incident's roll.
        // Keep ordinary leadership and any resistance that came from another issuer.
        if (can_credit && can_resist && !prevented_rout && panic_resistance > resistance_without_player)
            prevented_rout = !DisciplineTest(world, regiment, probability, salt, resistance_without_player);
        return false;
    };
    if (uint64_t(regiment.ranged_losses) * 2 > regiment.discipline_window_count) {
        fails = true;
        cause = "panic: lost over half the regiment to shooting";
    } else if (!regiment.ranged_checked &&
               uint64_t(regiment.ranged_losses) * 3 > regiment.discipline_window_count) {
        regiment.ranged_checked = true;
        check(true, 0.f, 0x52414e47ull, "panic: sustained shooting losses");
    }
    if (pressure.melee_shock == AttackAspect::Rear)
        check(true, .15f, 0x52454152ull, "panic: attacked from the rear");
    else if (pressure.melee_shock == AttackAspect::Flank)
        check(true, .10f, 0x464c414eull, "panic: attacked on the flank");
    if (regiment.melee_engaged && regiment.melee_opponent &&
        (regiment.melee_contact_since == world.tick || regiment.melee_contact_since == world.tick + 1)) {
        const auto enemy_magic = MagicModifiers(world,regiment.melee_opponent);
        if (!check((enemy_magic.flags & 1024) != 0, .1f, 0x46454152ull, "panic: enchanted enemy in melee", false))
            check(enemy_magic.dread_checks > 1, .1f, 0x4645415232ull, "panic: enchanted enemy in melee", false);
        const auto *enemy = FindRegiment(world, regiment.melee_opponent);
        check(enemy && IsBansrotRegiment(world, *enemy), .18f, 0x42414e53524f54ull, "panic: demons of Bansrot in melee");
    }
    check(new_breach, .45f, 0x425245414348ull, "panic: enemy column broke through the line");
    check(pressure.commander_lost, .05f, 0x434f4d4dull, "panic: lost the regiment commander", false);
    for (uint64_t i = 0; i < pressure.standards_captured; ++i)
        check(true, .10f, StandardCaptureSalt + i, StandardCapturePanicReason);
    if (check(pressure.army_commander_lost, .10f, 0x41524d59ull,
              "panic: lost the army commander", false))
        regiment.cannot_rally = true;
    if (retreat_through && !regiment.retreat_overlap) {
        if (pressure.retreat_size > count) {
            fails = true;
            cause = "panic: swept along by a larger fleeing regiment";
        } else {
            check(true, 0.f, 0x414c4c59ull, "panic: swept along by an equal fleeing regiment");
        }
    }
    regiment.retreat_overlap = retreat_through;
    if (world.tick + 1 >= regiment.discipline_window_until) {
        const auto loss = int64_t(regiment.melee_losses) - int64_t(regiment.melee_kills);
        const float share = float(std::max<int64_t>(0, loss)) /
                            float(std::max<uint64_t>(1, regiment.discipline_window_count));
        const float resolve_margin = std::min(morale, regiment.cohesion) - PanicThreshold;
        // The window decides a *lost exchange*, not each individual death. The
        // surviving formation may already have less resolve after a severe shock.
        constexpr float MeaningfulExchangeLoss = .05f;
        if (share >= MeaningfulExchangeLoss && share * 5.f > resolve_margin)
            check(true, std::min(.60f, share * 1.5f), 0x4d454c45ull,
                  regiment.melee_kills ? "panic: lost the melee exchange" :
                                         "panic: could not break the enemy defense");
        regiment.discipline_window_count = count;
        regiment.ranged_losses = regiment.melee_losses = regiment.melee_kills = 0;
        regiment.ranged_checked = regiment.rear_checked = false;
        regiment.melee_attack_aspects = 0;
        regiment.discipline_window_until = world.tick + 1 + DisciplineWindowTicks;
    }
    const float morale_floor = stand_fast && MagicMoralePenalty(world, regiment.id) == 0.f ? .14f : PanicThreshold;
    if (!regiment.requires_undead_leadership && !bansrot && !regiment.panic &&
        (fails || morale <= morale_floor || fresh_attrition)) {
        regiment.panic = true;
        if (encircled) {
            RemoveRoutedRegiment(world, regiment, "rout: surrounded under front and rear attack");
            return;
        }
        const float escape_length = Length(pressure.escape);
        regiment.rout_direction = escape_length > .1f ? pressure.escape * (1.f / escape_length)
            : new_breach ? Forward(regiment.pose.yaw) * -1.f : Vec3{};
        command::WakeCommandForPanicChange(world, regiment.id);
        regiment.calm_counter = 0;
        regiment.cohesion = std::min(regiment.cohesion, .38f);
        ClearManeuver(regiment);
        if (regiment.order && (IsAttacking(regiment.order->type) ||
                               regiment.order->type == OrderType::MoveTo))
            regiment.order->status = OrderStatus::Cancelled;
        Emit(world, regiment, cause.empty() ? "panic: withdraw to rally point" : std::string(cause));
    } else if (prevented_rout) {
        contribution->saved_regiments.push_back(regiment.id);
    }

    const bool undisturbed = !inside_line && !retreat_through && !regiment.melee_engaged &&
                             regiment.last_damage_tick <= world.tick;
    if (regiment.panic) {
        if (regiment.individual_routing && !regiment.rout_to_rally &&
            world.scenario.field_bounds && !regiment.route.empty()) {
            std::erase_if(regiment.units, [&](UnitId id) {
                const auto &unit = *FindUnit(world, id);
                if (unit.control == ControlMode::PlayerControlled || unit.rout_waypoint < regiment.route.size())
                    return false;
                LeaveBattlefield(world, id);
                return true;
            });
        }
        if (regiment.units.empty() || (!regiment.individual_routing && ReachedFieldEdge(world, regiment))) {
            RemoveRoutedRegiment(world, regiment, "rout: fled off the battlefield");
            return;
        }
        regiment.panic_loss_count = count;
        const bool rally_clear = RallyAreaClear(world, regiment);
        if (undisturbed && rally_clear) {
            if (regiment.calm_counter < std::numeric_limits<Tick>::max())
                ++regiment.calm_counter;
            if (HasOfficerOrder(world, regiment, OfficerOrderAction::RallyToStandard) &&
                regiment.calm_counter < std::numeric_limits<Tick>::max())
                ++regiment.calm_counter;
        } else {
            regiment.calm_counter = 0;
        }
        const auto leadership_delay =
            Tick(double(staff.calm_ticks) * .5 * (1.f - staff.leadership));
        if (rally_clear && regiment.calm_counter >= staff.calm_ticks &&
            regiment.calm_counter - staff.calm_ticks >= leadership_delay &&
            ((world.officers.empty() && !world.command_state) ||
             DisciplineTest(world, regiment, staff.leadership, 0x52414c4cull))) {
            RecordHeroRally(world, regiment);
            regiment.panic = false;
            command::WakeCommandForPanicChange(world, regiment.id);
            regiment.calm_counter = 0;
            regiment.morale = std::max(regiment.morale, .62f);
            regiment.cohesion = std::max(regiment.cohesion, .48f);
            regiment.ai_action = OrderType::Hold;
            regiment.rout_direction = {};
            if (regiment.individual_routing)
                regiment.pose = regiment.route.back();
            regiment.individual_routing = regiment.rout_to_rally = false;
            regiment.rout_progress_tick = 0;
            for (const auto id : regiment.units)
                FindUnit(world, id)->rout_waypoint = 0;
            ClearManeuver(regiment);
            regiment.order->status = OrderStatus::Completed;
            Emit(world, regiment, "rallied: hold and reform ranks");
        } else if (regiment.calm_counter >= staff.calm_ticks &&
                   regiment.calm_counter - staff.calm_ticks >= leadership_delay) {
            regiment.calm_counter = 0;
        }
    } else if (undisturbed) {
        regiment.morale =
            std::min(1.f, regiment.morale + TickSeconds * (.08f + .05f * staff.leadership +
                                                           .04f * staff.standard));
        regiment.cohesion =
            std::min(1.f, regiment.cohesion +
                              TickSeconds * (.11f + .04f * staff.leadership + .1f * staff.music) *
                                  (1.f + presence.CohesionRecovery()));
    }

    if (!regiment.disordered && regiment.cohesion < DisorderThreshold) {
        regiment.disordered = true;
        Emit(world, regiment,
             retreat_through ? "formation disordered: allied retreat"
             : pressure.artillery_shots ? "formation disordered: artillery fire"
             : cavalry_disruption > 0.f ? "formation disordered: cavalry impact"
             : new_breach ? "formation disordered: enemy column broke through the line"
                          : "formation disordered: combat shock");
    } else if (regiment.disordered && !regiment.panic && regiment.cohesion >= ReformThreshold) {
        regiment.disordered = false;
        Emit(world, regiment, "formation reformed", EventKind::FormationReformed);
    }
}
} // namespace

void UpdateRegimentDiscipline(World &world, const LocalMelee *contact) {
    UpdateRegimentDiscipline(world, contact, nullptr);
}

void UpdateRegimentDiscipline(World &world, const LocalMelee *contact, PersonalContribution *contribution) {
    std::vector<Pressure> pressures(world.regiments.size());
    if (world.scenario.rules.regiment_tactics) {
        CollectImpact(world, pressures);
        CollectRetreats(world, pressures);
    }
    bool regiment_left = false;
    std::optional<LocalMelee> legacy_contact;
    for (size_t i = 0; i < world.regiments.size(); ++i) {
        auto &regiment = world.regiments[i];
        if (!regiment.wall_detachment && !regiment.units.empty() &&
            (world.scenario.rules.regiment_tactics || regiment.requires_undead_leadership)) {
            if (world.scenario.rules.regiment_tactics)
                ApplyDirectionalMeleeShock(world, regiment, pressures[i], contact, legacy_contact);
            UpdateRegiment(world, regiment, pressures[i], contribution);
            regiment_left |= regiment.units.empty();
        }
    }
    if (!regiment_left || world.regiments.empty() || std::ranges::all_of(world.regiments, [&](const auto &r) {
            return r.team == world.regiments.front().team;
        }))
        return;
    const auto survivor = std::ranges::find_if(world.regiments, [](const auto &r) { return !r.units.empty(); });
    const auto defenders = LivingCourtyardArmyCommand(world);
    if (survivor == world.regiments.end()) {
        world.outcome = defenders ? BattleOutcome::Victory : BattleOutcome::Draw;
        if (defenders)
            world.winner_team = *defenders;
    } else if ((!defenders || *defenders == survivor->team) &&
               std::ranges::none_of(world.regiments, [&](const auto &r) {
                 return !r.units.empty() && r.team != survivor->team;
             })) {
        world.outcome = BattleOutcome::Victory;
        world.winner_team = survivor->team;
    }
}
} // namespace battle
