#include "Heroism.h"
#include "Fortress.h"
#include "FortressBodies.h"
#include "LocalMelee.h"
#include "MagicRules.h"
#include "OfficerOrderRules.h"
#include "PersonalCombatRules.h"
#include "battle/Officers.h"
#include "battle/Formation.h"
#include "battle/Terrain.h"

namespace battle {
namespace {
using Deed = HeroicDeed;
constexpr Tick Recovery = 200, Support = 80;
constexpr float LineReach = 12.f;

void Notify(World &w, Deed deed, UnitId actor, UnitId target, RegimentId regiment, Vec3 point,
            float amount = 0.f, Tick until = 0, EventId cause = {}) {
    // Combat roll salts depend on event IDs. These notifications are observational.
    BattleEvent event{{}, w.tick + 1, EventKind::HeroicDeed, actor, target, regiment, amount, {}};
    event.deed = deed;
    event.aim_point = point;
    event.due_tick = until;
    event.cause = cause;
    w.events.push_back(event);
}

bool Officer(const World &w, const UnitState &unit) {
    return std::ranges::any_of(w.officers, [&](const OfficerSpec &o) {
        return o.unit == unit.id && (o.role == 1 || o.role == 2);
    });
}

void RestoreDiscipline(RegimentState &r, float gain) {
    r.morale = std::min(1.f, r.morale + gain);
    r.cohesion = std::min(1.f, r.cohesion + gain);
}

void Push(World &w, RegimentState &r, Tick duration = Support) {
    r.hero.push_until = std::max(r.hero.push_until, w.tick + 1 + duration);
}

bool Ready(const World &w, const RegimentState &r) {
    return !r.panic && !r.units.empty() && w.tick >= r.hero.ready_tick;
}

void Victory(World &w, const PendingAttack &attack, const UnitState &actor, UnitState &enemy) {
    const auto team = UnitTeam(w, actor);
    const auto origin = actor.pose.position;
    const auto era = w.scenario.rules.hero_era;
    const bool reciprocal = enemy.melee_threat_until > w.tick && enemy.melee_threat == actor.id;
    if (!enemy.officer_defeat_counted && Officer(w, enemy)) {
        enemy.officer_defeat_counted = true;
        const bool duel = (era == HeroEra::HighMedieval || era == HeroEra::LateMedieval) &&
            !attack.projectile && reciprocal && Officer(w, actor);
        const float gain = duel ? .16f : .10f;
        for (auto &ally : w.regiments)
            if (ally.team == team && !ally.panic && !ally.units.empty() &&
                Distance(origin, ally.pose.position) <= LineReach)
                RestoreDiscipline(ally, gain);
        Notify(w, duel ? Deed::DuelWon : Deed::OfficerDefeated, actor.id, enemy.id, actor.regiment,
               origin, gain, 0, attack.id);
    }
    const auto threat = enemy.melee_threat_until > w.tick ? enemy.melee_threat : enemy.attack_target;
    const auto *saved = FindUnit(w, threat);
    if (!saved || !saved->alive || saved->id == actor.id || saved->regiment == actor.regiment ||
        !saved->regiment || UnitTeam(w, *saved) != team || Distance(origin, saved->pose.position) > 5.f ||
        Distance(enemy.pose.position, saved->pose.position) > 3.f ||
        !FortressMeleePath(w, enemy.pose.position, saved->pose.position))
        return;
    const auto commander = Commander(w, saved->regiment);
    if (!commander || !std::ranges::any_of(w.officers, [&](const auto &o) {
            return o.id == commander && o.unit == saved->id;
        }))
        return;
    auto &ally = *FindRegiment(w, saved->regiment);
    Push(w, ally);
    Notify(w, Deed::CommanderSaved, actor.id, saved->id, ally.id, saved->pose.position, .15f,
           ally.hero.push_until, attack.id);
}

void Impact(World &w, const UnitState &actor, RegimentState &r, bool landing) {
    if (!Ready(w, r) || !actor.alive)
        return;
    const auto point = actor.pose.position;
    const auto radius = landing ? 4.f : 3.5f;
    const Tick duration = landing ? 16 : 10;
    FortressBodies bodies(w, nullptr, Obstacle{point.x - 6, point.y - 6, point.x + 6, point.y + 6});
    unsigned count = 0;
    for (auto &enemy : w.units) {
        const auto offset = enemy.pose.position - point;
        const float gap = Length(offset);
        if (!enemy.alive || gap > radius || std::abs(offset.z) > .6f || enemy.jump_started_tick ||
            UnitTeam(w, enemy) == r.team || !IsOrdinaryFootCombatant(w, enemy) ||
            enemy.personal_combat.stagger_until > w.tick + 1 || IsTimeSuspended(w, enemy.regiment, enemy.id) ||
            !FortressMeleePath(w, point, enemy.pose.position) || MagicBlocksShot(w, point, enemy.pose.position) ||
            UnitTerrainLimit(w, point, enemy.pose.position, .02f) < .999f)
            continue;
        // Per-target feedback identifies knockdowns without changing combat roll IDs.
        StaggerPersonalCombat(w, enemy, {}, w.tick + 1, duration, {});
        BattleEvent stagger{{}, w.tick + 1, EventKind::PersonalCombat, actor.id, enemy.id, actor.regiment,
                            float(duration), "staggered", w.tick + 1 + duration};
        stagger.personal_result = PersonalCombatResult::Stagger;
        w.events.push_back(stagger);
        if (!landing && gap > .01f && enemy.pose.position.z == 0.f) {
            const auto from = enemy.pose.position;
            auto to = from + offset * (.8f / gap);
            to.z = from.z;
            const auto fraction = std::min(bodies.MoveLimit(enemy, to), UnitTerrainLimit(w, from, to, bodies.Radius(enemy)));
            to = from + (to - from) * fraction;
            if (FortressMeleePath(w, from, to) && !MagicBlocksShot(w, from, to))
                bodies.Move(enemy, to);
        }
        if (++count == 6)
            break;
    }
    if (count) {
        r.hero.ready_tick = w.tick + Recovery;
        Notify(w, landing ? Deed::DragonLanding : Deed::TrollBlow, actor.id, {}, r.id, point,
               float(count), w.tick + 1 + duration);
    }
}

bool CloseLine(const RegimentState &r) {
    return !r.disordered && r.cohesion >= .65f && r.units.size() >= 2 &&
        !r.loose_skirmish && !HasStaggeredRanks(r.formation.shape) && r.formation.spacing_m <= 1.6f;
}

bool HasRole(const World &w, const RegimentState &r, auto predicate) {
    return std::ranges::any_of(r.units, [&](UnitId id) {
        const auto *unit = FindUnit(w, id);
        return unit && unit->alive && predicate(*unit);
    });
}

bool WithinLineReach(const RegimentState &r, Vec3 point) {
    const auto offset = point - r.pose.position;
    const auto size = Footprint(r);
    const float side = std::max(0.f, std::abs(Dot(offset, Right(r.pose.yaw))) - .5f * size.width_m);
    const float front = std::max(0.f, std::abs(Dot(offset, Forward(r.pose.yaw))) - .5f * size.depth_m);
    return std::hypot(side, front, offset.z) <= LineReach;
}

bool AdjacentLines(const RegimentState &a, const RegimentState &b) {
    if (std::abs(a.pose.position.z - b.pose.position.z) > LineReach)
        return false;
    if (RectanglesOverlap(a.pose, Footprint(a), b.pose, Footprint(b)))
        return true;
    // For disjoint oriented rectangles the minimum separation is attained
    // between a corner on one footprint and an edge of the other.
    const auto near_corner = [](const RegimentState &line, const RegimentState &other) {
        const auto size = Footprint(line);
        const auto side = Right(line.pose.yaw) * (.5f * size.width_m);
        const auto front = Forward(line.pose.yaw) * (.5f * size.depth_m);
        const auto centre = line.pose.position;
        return WithinLineReach(other, centre + side + front) || WithinLineReach(other, centre + side - front) ||
               WithinLineReach(other, centre - side + front) || WithinLineReach(other, centre - side - front);
    };
    return near_corner(a, b) || near_corner(b, a);
}

void LeadOrcs(World &w, const UnitState &actor) {
    for (auto &ally : w.regiments) {
        if (ally.team != UnitTeam(w, actor) || !Ready(w, ally) || !WithinLineReach(ally, actor.pose.position) ||
            !HasRole(w, ally, [](const UnitState &u) { return u.orc && !u.orc_chief; }))
            continue;
        Push(w, ally);
        ally.hero.ready_tick = w.tick + Recovery;
        ally.hero.march_until = w.tick + 1 + Support;
        Notify(w, Deed::OrcCharge, actor.id, {}, ally.id, actor.pose.position, .2f, ally.hero.march_until);
        return;
    }
}

void SupportLines(World &w, RegimentState &r, UnitId issuer) {
    const bool ancient = w.scenario.rules.hero_era == HeroEra::Ancient;
    if (!Ready(w, r) || (ancient && !CloseLine(r)))
        return;
    const auto gun = [](const UnitState &u) { return UsesGunpowder(u.ranged_weapon); };
    const auto pike = [](const UnitState &u) { return u.pikeman; };
    const bool shooters = !ancient && HasRole(w, r, gun);
    const bool pikes = !ancient && HasRole(w, r, pike);
    for (auto &ally : w.regiments) {
        if (ally.team != r.team || !Ready(w, ally) || !AdjacentLines(ally, r))
            continue;
        const bool pair = ancient ? ally.id != r.id && CloseLine(ally) :
            (shooters && HasRole(w, ally, pike)) || (pikes && HasRole(w, ally, gun));
        if (!pair)
            continue;
        for (auto *line : {&r, &ally}) {
            if (!Ready(w, *line))
                continue;
            RestoreDiscipline(*line, .08f);
            Push(w, *line);
            line->hero.ready_tick = w.tick + Recovery;
        }
        Notify(w, ancient ? Deed::ShieldLine : Deed::PikeAndShot, issuer, {}, ally.id, r.pose.position,
               .15f, r.hero.push_until);
        return;
    }
}

Vec3 BayCentre(const FortressWallBay &bay) {
    return {.5f * (bay.bounds.min_x + bay.bounds.max_x), .5f * (bay.bounds.min_y + bay.bounds.max_y), bay.height};
}
} // namespace

void RecordHeroLaunch(World &w, PendingAttack &attack, UnitState &actor, bool volley) {
    const auto era = w.scenario.rules.hero_era;
    if (era == HeroEra::None)
        return;
    attack.player_launched = actor.id == w.controlled && actor.control == ControlMode::PlayerControlled;
    if (!attack.projectile && attack.target) {
        actor.melee_threat = attack.target;
        actor.melee_threat_until = w.tick + 30;
    }
    if (!volley || !attack.projectile || !UsesGunpowder(actor.ranged_weapon))
        return;
    auto &r = *FindRegiment(w, actor.regiment);
    if (!w.controlled || r.officer_order.issuer != w.controlled)
        return;
    if (era == HeroEra::NorthernWar) {
        r.hero.volley_leader = w.controlled;
        r.hero.volley_until = w.tick + 61;
    } else if (era == HeroEra::Renaissance && Ready(w, r)) {
        SupportLines(w, r, w.controlled);
        // Only the first released shot needs to search for supporting pikes.
        r.hero.ready_tick = std::max(r.hero.ready_tick, w.tick + 1);
    }
}

void RecordHeroHit(World &w, const PendingAttack &attack, const UnitState &actor, bool lethal, bool charge) {
    auto *enemy = FindUnit(w, attack.target);
    if (!enemy || UnitTeam(w, actor) == UnitTeam(w, *enemy))
        return;
    if (lethal)
        Victory(w, attack, actor, *enemy);
    if (!attack.projectile && actor.orc_chief && w.scenario.rules.hero_era == HeroEra::Magic)
        LeadOrcs(w, actor);
    auto *r = FindRegiment(w, actor.regiment);
    if (attack.projectile || !r || !Ready(w, *r))
        return;
    const auto era = w.scenario.rules.hero_era;
    if (era == HeroEra::Magic && EffectiveMonsterKind(actor) == MonsterKind::Troll) {
        Impact(w, actor, *r, false);
        return;
    }
    const bool mounted = era == HeroEra::HighMedieval && charge && actor.troop == UnitTroop::Mounted;
    const bool counter = era == HeroEra::Sengoku && attack.personal_result == PersonalCombatResult::CounterStrike &&
        actor.perfect_reply_until > w.tick;
    if (mounted || counter) {
        r->hero.ready_tick = w.tick + Recovery;
        if (mounted)
            Push(w, *r);
        else
            RestoreDiscipline(*r, .12f);
        Notify(w, mounted ? Deed::MountedCharge : Deed::CounterStrike, actor.id, enemy->id, r->id,
               actor.pose.position, mounted ? .15f : .12f, mounted ? r->hero.push_until : 0, attack.id);
    }
}

void RecordHeroLanding(World &w, const UnitState &actor) {
    if (w.scenario.rules.hero_era == HeroEra::Magic && w.controlled == actor.id &&
        EffectiveMonsterKind(actor) == MonsterKind::Dragon)
        if (auto *r = FindRegiment(w, actor.regiment))
            Impact(w, actor, *r, true);
}

void RecordWallAscent(World &w, const UnitState &actor) {
    if (w.scenario.rules.hero_era == HeroEra::None || !actor.alive || actor.jump_started_tick || actor.time_skiff ||
        !IsSiegeAttacker(w, UnitTeam(w, actor)))
        return;
    auto *r = FindRegiment(w, actor.regiment);
    if (r && (r->flight_capable || IsDeploying(w, *r)))
        return;
    const auto bays = FortressWallBays(w);
    const auto index = FortressWallBayAt(bays, actor.pose.position);
    if (!index)
        return;
    const auto centre = BayCentre(bays[*index]);
    if (std::ranges::find(w.claimed_wall_bays, centre) != w.claimed_wall_bays.end())
        return;
    w.claimed_wall_bays.push_back(centre);
    if (actor.id != w.controlled)
        return;
    // Independent army commanders have no home regiment. Find nearby followers,
    // resolving equal distances in the world's stable regiment order.
    if (!r) {
        float closest = LineReach;
        for (auto &ally : w.regiments) {
            if (ally.team != UnitTeam(w, actor) || ally.panic || ally.flight_capable || IsDeploying(w, ally))
                continue;
            const auto gap = Distance(actor.pose.position, ally.pose.position);
            if (gap < closest && HasRole(w, ally, [](const UnitState &u) {
                    return u.troop != UnitTroop::Mounted && u.platform == BattlePlatform::None;
                })) {
                closest = gap;
                r = &ally;
            }
        }
    }
    if (r)
        Push(w, *r, w.scenario.rules.hero_era == HeroEra::LateMedieval ? 140 : Support);
    Notify(w, Deed::FirstOnWall, actor.id, {}, r ? r->id : RegimentId{}, actor.pose.position,
           r ? .15f : 0.f, r ? r->hero.push_until : 0);
}

void RecordTrophy(World &w, const RegimentStandardState &flag, UnitId actor) {
    if (w.scenario.rules.hero_era != HeroEra::None && actor == w.controlled)
        Notify(w, Deed::StandardCaptured, actor, flag.original_bearer, flag.owner, flag.position);
}

void InterruptHeroHold(RegimentState &r) {
    auto &h = r.hero;
    h.holder = h.fallen_bearer = {};
    h.hold_until = h.holding_since = 0;
    h.fall_point = {};
}

void RecordStandardLoss(World &w, const RegimentStandardState &flag, UnitId bearer) {
    if (w.scenario.rules.hero_era == HeroEra::None || flag.capturing_team)
        return;
    auto *r = FindRegiment(w, flag.owner);
    const auto *actor = FindUnit(w, w.controlled);
    if (!r || r->panic || !actor || actor->regiment != r->id || !actor->alive ||
        Distance(actor->pose.position, flag.position) > 4.f || !WithinLineReach(*r, flag.position))
        return;
    r->hero.holder = actor->id;
    r->hero.fallen_bearer = bearer;
    r->hero.fall_point = flag.position;
    r->hero.hold_until = w.tick + 61;
}

void RecordHeroRally(World &w, const RegimentState &r) {
    if (w.scenario.rules.hero_era == HeroEra::None || !r.panic || !r.order || !r.order->player_direct ||
        r.order->type != OrderType::Rally)
        return;
    const auto officer = std::ranges::find(w.officers, r.order->issuer, &OfficerSpec::id);
    if (officer != w.officers.end())
        Notify(w, Deed::Rallied, officer->unit, {}, r.id, r.pose.position);
}

void AdvanceHeroism(World &w) {
    const auto era = w.scenario.rules.hero_era;
    if (era == HeroEra::None)
        return;
    const auto *actor = FindUnit(w, w.controlled);
    for (auto &r : w.regiments) {
        auto &h = r.hero;
        if (h.holder) {
            if (!actor || actor->id != h.holder || !actor->alive || actor->regiment != r.id || r.panic ||
                actor->jump_started_tick || Distance(actor->pose.position, h.fall_point) > 4.f ||
                !WithinLineReach(r, h.fall_point) || !FortressMeleePath(w, actor->pose.position, h.fall_point)) {
                InterruptHeroHold(r);
            } else if (w.tick + 1 >= h.hold_until) {
                RestoreDiscipline(r, .18f);
                Notify(w, Deed::StandardHeld, actor->id, h.fallen_bearer, r.id, h.fall_point, .18f);
                InterruptHeroHold(r);
            }
        }
        if (h.volley_until && (w.tick >= h.volley_until || h.volley_leader != w.controlled || r.panic)) {
            h.volley_until = 0;
            h.volley_leader = {};
        }
        if ((era == HeroEra::Ancient || era == HeroEra::Renaissance) && Ready(w, r) && actor &&
            r.officer_order.issuer == actor->id && WithinLineReach(r, actor->pose.position) &&
            (HasOfficerOrder(w, r, OfficerOrderAction::HoldFormation) ||
             HasOfficerOrder(w, r, OfficerOrderAction::StandFast)) &&
            (era != HeroEra::Ancient || CloseLine(r))) {
            if (!h.holding_since)
                h.holding_since = w.tick + 1;
            if ((w.tick + 2 - h.holding_since) % 20 == 0)
                SupportLines(w, r, actor->id);
        } else
            h.holding_since = 0;
    }
    if (era == HeroEra::Magic && actor) {
        const auto count = w.events.size();
        for (size_t i = 0; i < count; ++i) {
            const auto &e = w.events[i];
            if (e.kind == EventKind::GraveManaHarvested && e.target == actor->id && e.amount > 0.f)
                Notify(w, Deed::SoulHarvest, actor->id, e.source, actor->regiment, actor->pose.position, e.amount);
        }
    }
}

void RecordHeroMovement(World &w, RegimentState &r, Vec3 previous) {
    const auto era = w.scenario.rules.hero_era;
    if ((era != HeroEra::NorthernWar && era != HeroEra::Napoleonic && era != HeroEra::Magic) ||
        !Ready(w, r) || !w.controlled || !r.order || !r.order->player_direct ||
        r.order->status != OrderStatus::Active || (r.order->type != OrderType::MoveTo && !IsAttacking(r.order->type)) ||
        Distance(previous, r.pose.position) < .001f)
        return;
    const auto *actor = FindUnit(w, w.controlled);
    const auto issuer = std::ranges::find(w.officers, r.order->issuer, &OfficerSpec::id);
    if (!actor || issuer == w.officers.end() || issuer->unit != actor->id ||
        !WithinLineReach(r, actor->pose.position))
        return;
    auto &h = r.hero;
    if (era == HeroEra::NorthernWar) {
        if (h.volley_leader != actor->id || h.volley_until <= w.tick || r.order->created_tick + 61 <= h.volley_until ||
            (!HasOfficerOrder(w, r, OfficerOrderAction::Advance) && !IsAttacking(r.order->type)))
            return;
        h.volley_leader = {};
        h.volley_until = 0;
        h.march_until = w.tick + 1 + Support;
        h.ready_tick = w.tick + Recovery;
        Notify(w, Deed::VolleyAdvance, actor->id, {}, r.id, r.pose.position, .2f, h.march_until);
        return;
    }
    if (era == HeroEra::Magic) {
        if (actor->orc_chief)
            LeadOrcs(w, *actor);
        return;
    }
    if (h.reserve_used || r.fatigue > .25f || r.disordered ||
        r.melee_engaged || r.last_damage_tick || r.units.size() * 10 < r.initial_count * 9)
        return;
    for (auto &ally : w.regiments) {
        if (ally.team != r.team || !Ready(w, ally) || Distance(ally.pose.position, r.pose.position) > LineReach)
            continue;
        if (ally.id == r.id || (!ally.melee_engaged &&
            (!ally.last_damage_tick || ally.last_damage_tick + 100 < w.tick)))
            continue;
        h.reserve_used = true;
        RestoreDiscipline(ally, .12f);
        h.ready_tick = ally.hero.ready_tick = w.tick + Recovery;
        ally.hero.march_until = w.tick + 1 + Support;
        Notify(w, Deed::ReserveCommitted, actor->id, {}, ally.id, ally.pose.position,
               .2f, ally.hero.march_until);
        return;
    }
}

bool ValidHeroism(const World &w) {
    const auto era = w.scenario.rules.hero_era;
    const bool legacy = era == HeroEra::None;
    const auto ahead = [&](Tick t, Tick span) { return t > w.tick && t - w.tick > span; };
    if (legacy && std::ranges::any_of(w.attacks, &PendingAttack::player_launched))
        return false;
    for (const auto &u : w.units) {
        if (legacy && (u.melee_threat || u.officer_defeat_counted))
            return false;
        if (bool(u.melee_threat) != bool(u.melee_threat_until) || ahead(u.melee_threat_until, 30) ||
            (u.melee_threat && (!FindUnit(w, u.melee_threat) || u.melee_threat == u.id)) ||
            (u.perfect_reply_until && (era != HeroEra::Sengoku || ahead(u.perfect_reply_until, 11))))
            return false;
    }
    for (const auto &r : w.regiments) {
        const auto &h = r.hero;
        if (h == HeroSupport{})
            continue;
        if (legacy || !Finite(h.fall_point) || ahead(h.push_until, 141) || ahead(h.march_until, 81) ||
            ahead(h.ready_tick, Recovery) || ahead(h.hold_until, 61) || ahead(h.volley_until, 61) ||
            h.holding_since > w.tick || bool(h.holder) != bool(h.hold_until) ||
            bool(h.holder) != bool(h.fallen_bearer) || bool(h.volley_leader) != bool(h.volley_until) ||
            (h.reserve_used && era != HeroEra::Napoleonic) ||
            (h.volley_leader && (era != HeroEra::NorthernWar || !FindUnit(w, h.volley_leader))) ||
            (h.holder && (h.holder != w.controlled || !FindUnit(w, h.fallen_bearer) ||
                          !FindUnit(w, h.holder) || FindUnit(w, h.holder)->regiment != r.id)))
            return false;
    }
    if (w.claimed_wall_bays.empty())
        return true;
    if (legacy || !w.scenario.fortress)
        return false;
    const auto bays = FortressWallBays(w);
    if (w.claimed_wall_bays.size() > bays.size() + w.siege_segments.size())
        return false;
    for (const auto centre : w.claimed_wall_bays) {
        if (std::ranges::count(w.claimed_wall_bays, centre) != 1)
            return false;
        if (std::ranges::any_of(bays, [&](const auto &bay) { return centre == BayCentre(bay); }))
            continue;
        const auto &fort = *w.scenario.fortress;
        if (!std::ranges::any_of(w.scenario.siege_segments, [&](const auto &spec) {
                return spec.kind == SiegeSegmentKind::Wall &&
                    centre == BayCentre({spec.bounds, fort.center.z + fort.walk_height});
            }))
            return false;
    }
    return true;
}
} // namespace battle
