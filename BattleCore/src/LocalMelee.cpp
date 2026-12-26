#include "LocalMelee.h"
#include "battle/command/CommandAudit.h"
#include "CombatGeometry.h"
#include "MagicRules.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "Fortress.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "CavalryTuning.h"
#include "ArmyStaff.h"
#include "MagicRules.h"
#include "FieldCombat.h"
#include "FlightRules.h"
#include "OfficerPresence.h"
#include "battle/Formation.h"
#include "battle/Navigation.h"
#include "battle/Officers.h"
#include <limits>

namespace battle {
namespace {
constexpr float PlatformMeleeMargin = .25f;
constexpr float PlatformContactMargin = .5f;

bool HighFlightPair(const UnitState &a, const RegimentState *a_regiment, float a_height,
                    const UnitState &b, const RegimentState *b_regiment, float b_height) {
    return (!a_regiment || a_regiment != b_regiment) &&
           InHighAirspace(a.time_skiff || (a_regiment && a_regiment->flight_capable), a_height) &&
           InHighAirspace(b.time_skiff || (b_regiment && b_regiment->flight_capable), b_height);
}

bool HasLargeMeleeBody(const UnitState &unit) {
    return unit.platform != BattlePlatform::None || unit.dragon_body_wound_limit;
}
bool IsReformingMember(const UnitState &unit) {
    return unit.alive && unit.control == ControlMode::FormationControlled && !unit.skirmisher &&
        !unit.skirmisher_returning && !HasLargeMeleeBody(unit) && !unit.time_skiff;
}
constexpr float ContactSpacingMargin = .55f;
constexpr float AssaultGapReach = 4.5f;
constexpr Tick SustainedContactTicks = 30;

Tick ContactDuration(const RegimentState &regiment, Tick now) {
    return regiment.melee_contact_since && regiment.melee_contact_since < now
        ? now - regiment.melee_contact_since : 0;
}

Tick ContactReactionDelay(UnitId unit) {
    // A deterministic spread of .10 to .85 seconds keeps mirrored files from moving in lockstep.
    return 2 + ((unit.value * 0x9e3779b97f4a7c15ull) >> 60);
}

template <typename TryShoulder>
bool FollowSupportBypass(UnitState &unit, Tick now, float preferred, bool committed, TryShoulder try_shoulder) {
    const float side = unit.melee_bypass_side ? float(unit.melee_bypass_side) : preferred;
    const auto schedule_retry = [&] {
        // A blocked file retries after 1.2–1.95 seconds, staggered across soldiers.
        unit.melee_bypass_retry_tick = now + 22 + ContactReactionDelay(unit.id);
    };
    const auto attempt = [&](float shoulder, bool restart) {
        const auto heading = unit.contact_travel;
        if (restart)
            unit.contact_travel = {};
        bool made_progress = false;
        if (!try_shoulder(shoulder, made_progress)) {
            unit.contact_travel = heading;
            return false;
        }
        unit.bypassing = true;
        unit.melee_bypass_side = int8_t(shoulder);
        if (made_progress)
            unit.melee_bypass_retry_tick = 0;
        else if (!unit.melee_bypass_retry_tick)
            schedule_retry();
        return true;
    };
    if (committed && unit.melee_bypass_retry_tick && now >= unit.melee_bypass_retry_tick) {
        schedule_retry();
        return attempt(-side, true) || attempt(side, true);
    }
    if (attempt(side, false) || (!committed && attempt(-side, false)))
        return true;
    if (committed && !unit.melee_bypass_retry_tick)
        schedule_retry();
    return false;
}

float ContactLooseness(Tick duration, Tick delay = 0) {
    const Tick starts = SustainedContactTicks + delay;
    return duration > starts ? std::min(1.f, float(duration - starts) / 80.f) : 0.f;
}

float FileLooseness(const UnitState &unit, const RegimentState &regiment, float contact_looseness) {
    if (regiment.formation.slot_stagger > 0.f)
        return contact_looseness;
    // A drilled gunpowder line may lose alignment in prolonged bayonet contact.
    // Hoplite, phalanx and legion files keep their existing lane behavior.
    return UsesGunpowder(unit.ranged_weapon) ? std::max(0.f, contact_looseness - .50f) : 0.f;
}

Vec3 Ground(Vec3 p) {
    return {p.x, p.y, 0};
}

bool HoldsContact(const RegimentState &r) {
    return !r.panic && !IsWithdrawing(r.ai_action);
}

bool IsSecondRankPike(const UnitState &unit, const RegimentState &r) {
    const auto columns = r.formation.columns;
    return unit.troop == UnitTroop::Spearman && !unit.archer && unit.weapon.range >= 2.8f &&
        r.formation.shape == FormationShape::Rectangle && !r.panic && !r.disordered && r.cohesion >= .65f &&
        unit.slot_index >= columns && unit.slot_index - columns < columns && IsAtFormationPost(r, unit);
}

bool SeparatedFromLine(const UnitState &unit, const RegimentState &regiment) {
    const float spacing = regiment.formation.spacing_m;
    const auto gap = Ground(unit.pose.position - unit.slot.position);
    const float margin = std::max(.8f, spacing);
    if (Dot(gap, gap) <= margin * margin)
        return false;
    const auto offset = Ground(unit.pose.position - regiment.pose.position);
    const auto bounds = Footprint(regiment);
    return std::abs(Dot(offset, Forward(regiment.pose.yaw))) > bounds.depth_m * .5f + margin ||
           std::abs(Dot(offset, Right(regiment.pose.yaw))) > bounds.width_m * .5f + margin;
}

void Face(UnitState &u, Vec3 point) {
    const Vec3 offset = Ground(point - u.pose.position);
    if (Dot(offset, offset) > 1e-8f)
        u.pose.yaw = std::atan2(offset.y, offset.x);
}
} // namespace

WeaponSpec DaggerWeapon(const UnitState &unit) {
    if (IsElephant(unit.platform))
        return {2.8f, 2.4f, 30, 4, 20.f, 1.f};
    if (unit.ranged_weapon == RangedWeapon::Musket)
        return {2.1f, 1.75f, 24, 4, 20.f, 1.f};
    WeaponSpec dagger;
    dagger.damage = std::min(.9f, unit.weapon.damage * .35f);
    dagger.range = .95f;
    dagger.cooldown_ticks = 26;
    dagger.windup_ticks = 3;
    return dagger;
}

LocalMelee::LocalMelee(const World &w, float dt)
    : world_(w), start_(w.units.size()), unit_regiments_(w.units.size()), radii_(w.units.size()),
      windup_targets_(w.units.size()),
      engaged_(w.regiments.size()), personal_contact_(w.units.size()),
      opponents_(w.regiments.size()), max_step_(dt > 0.f ? std::numeric_limits<float>::min() : 0.f) {
    std::vector<UnitPosition> positions;
    positions.reserve(w.units.size());
    std::vector<bool> platform_regiments(w.regiments.size());
    for (const auto &u : w.units) {
        const auto *regiment = FindRegiment(w, u.regiment);
        unit_regiments_[UnitIndex(u)] = regiment;
        if (regiment && u.platform != BattlePlatform::None)
            platform_regiments[regiment - w.regiments.data()] = true;
    }
    for (const auto &u : w.units) {
        if (!u.alive || IsInTimeCorridor(w, u.regiment))
            continue;
        const size_t i = UnitIndex(u);
        const auto *r = unit_regiments_[i];
        start_[i] = u.pose.position;
        radii_[i] = r ? r->formation.body_radius_m : .25f;
        if (HasLargeMeleeBody(u))
            max_platform_radius_ = std::max(max_platform_radius_, radii_[i]);
        else if (r && platform_regiments[r - w.regiments.data()])
            radii_[i] = std::min(.3f, radii_[i]);
        else if (w.scenario.rules.sustained_melee && r && !r->panic &&
                 (r->formation.shape == FormationShape::Rectangle ||
                  r->formation.shape == FormationShape::Wedge)) {
            const auto &formation = r->formation;
            const float free_gap = std::max(0.f, formation.spacing_m - 2.f * radii_[i]);
            const float stagger = formation.shape == FormationShape::Rectangle ? formation.slot_stagger : 0.f;
            // Jitter can consume .4 of the free gap on each side of a post.
            const float room = std::max(0.f, free_gap * (.5f - .4f * stagger) - .01f);
            radii_[i] += std::min(room, u.troop == UnitTroop::Mounted ? .08f : .07f);
        }
        max_radius_ = std::max(max_radius_, radii_[i]);
        max_step_ = std::max(max_step_, std::max(u.speed * 1.45f, Length(u.desired_velocity)) * dt);
        positions.push_back({u.id, Ground(u.pose.position), r ? r->team : u.independent_team, i});
    }
    if (const auto *officer = FindUnit(w, w.controlled);
        officer && officer->alive && officer->platform == BattlePlatform::None) {
        const auto velocity = Ground(officer->desired_velocity);
        const float speed = Length(velocity);
        const auto record = speed > .01f ? std::ranges::find(w.officers, officer->id, &OfficerSpec::unit)
                                         : w.officers.end();
        // A possessed circle translates as one body. Its leader is not
        // walking independently through the neighbouring regiment.
        if (record != w.officers.end() && (record->role == 1 || record->role == 2) &&
            !(record->magic_circle && ControlledMagicCircleRegiment(w))) {
            officer_heading_ = velocity * (1.f / speed);
            const float lookahead = std::clamp(speed * .45f, 1.f, 3.f);
            const auto from = officer->pose.position;
            const auto goal = from + officer_heading_ * lookahead;
            const float radius = BodyRadius(*officer);
            officer_lookahead_ = lookahead * UnitTerrainLimit(w, from, goal, radius);
            if (officer_lookahead_ > .01f) {
                passing_officer_ = officer;
                officer_clearance_radius_ = officer->troop == UnitTroop::Mounted
                    ? std::max(radius, .375f) : radius;
            }
        }
    }
    if (w.scenario.rules.adaptive_battle) {
        unindexed_ = std::move(positions);
        DetectCoarseCandidates(dt);
    } else {
        index_.Rebuild(positions);
    }
    for (const auto &attack : w.attacks) {
        if (attack.projectile)
            continue;
        if (const auto *source = FindUnit(w, attack.source); source && source->alive) {
            auto &target = windup_targets_[UnitIndex(*source)];
            if (!target)
                target = attack.target;
        }
    }
    DetectContact();
}

void LocalMelee::DetectCoarseCandidates(float dt) {
    // These are bounds of the actual fighters, including stragglers and detached archers.
    // Keep the broad phase cheap even for a custom scenario with many independent figures.
    constexpr size_t MaxGroups = 256;
    const size_t regiments = world_.regiments.size();
    if (regiments > MaxGroups)
        return;
    coarse_groups_.resize(regiments);
    unit_groups_.resize(world_.units.size());
    for (size_t i = 0; i < regiments; ++i) {
        const auto &r = world_.regiments[i];
        auto &group = coarse_groups_[i];
        group.team = r.team;
        group.clear_march = r.formation.shape == FormationShape::Rectangle &&
            world_.scenario.obstacles.empty() && !r.panic && !r.melee_engaged &&
            !r.retreat_waypoint && r.slots.size() == r.units.size();
    }
    for (const auto &position : unindexed_) {
        const auto &u = world_.units[position.payload_index];
        const auto *r = Regiment(u);
        if (!r && coarse_groups_.size() == MaxGroups) {
            coarse_groups_.clear();
            return;
        }
        const size_t index = r ? size_t(r - world_.regiments.data()) : coarse_groups_.size();
        if (!r) {
            coarse_groups_.emplace_back();
            coarse_groups_.back().team = u.independent_team;
        }
        unit_groups_[position.payload_index] = index;
        auto &group = coarse_groups_[index];
        const auto p = position.position;
        if (group.count++ == 0) {
            group.min = group.max = p;
        } else {
            group.min = {std::min(group.min.x, p.x), std::min(group.min.y, p.y), 0.f};
            group.max = {std::max(group.max.x, p.x), std::max(group.max.y, p.y), 0.f};
        }
        group.max_range = std::max(group.max_range, u.archer ? DaggerWeapon(u).range : u.weapon.range);
        if ((u.archer || u.ranged_attack) && HasProjectileAmmunition(world_, u))
            group.max_range = std::max(group.max_range, MaxProjectileRange(world_, u));
        group.max_step = std::max(group.max_step,
                                  std::max(u.speed * 1.45f, Length(u.desired_velocity)) * dt);
        if (group.clear_march) {
            group.clear_march = r && u.control == ControlMode::FormationControlled &&
                !u.skirmisher && !u.skirmisher_returning && u.slot_index < r->slots.size() &&
                r->slots[u.slot_index].position == u.pose.position;
        }
    }
    const auto near = [](const CoarseGroup &a, const CoarseGroup &b, float margin) {
        return a.min.x <= b.max.x + margin && b.min.x <= a.max.x + margin &&
               a.min.y <= b.max.y + margin && b.min.y <= a.max.y + margin;
    };
    const float platform_reach = max_platform_radius_ > 0.f
        ? max_platform_radius_ + max_radius_ + PlatformMeleeMargin : 0.f;
    for (size_t i = 0; i < coarse_groups_.size(); ++i) {
        auto &a = coarse_groups_[i];
        if (!a.count)
            continue;
        // Two soldiers on distinct slots can each move one step. Losing the clearance
        // proof restores the normal swept per-body checks, including during sharp turns.
        if (a.clear_march) {
            const auto &r = world_.regiments[i];
            a.clear_march = r.formation.spacing_m >
                2.f * (r.formation.body_radius_m + a.max_step) + .002f;
        }
        for (size_t j = i + 1; j < coarse_groups_.size(); ++j) {
            auto &b = coarse_groups_[j];
            if (!b.count)
                continue;
            const float motion = a.max_step + b.max_step + .002f;
            if (near(a, b, motion + 2.f * max_radius_))
                a.clear_march = b.clear_march = false;
            if (a.team == b.team)
                continue;
            if (j < regiments && near(a, b, motion + std::max(4.f, platform_reach + PlatformContactMargin)))
                a.can_contact = b.can_contact = true;
            if (near(a, b, motion + std::max(a.max_range, platform_reach)))
                a.can_acquire = true;
            if (near(a, b, motion + std::max(b.max_range, platform_reach)))
                b.can_acquire = true;
        }
        if (a.can_contact)
            a.clear_march = false;
    }
}

void LocalMelee::DetectContact(FinalGroundIndex *positions) {
    std::fill(engaged_.begin(), engaged_.end(), false);
    std::fill(personal_contact_.begin(), personal_contact_.end(), false);
    std::fill(opponents_.begin(), opponents_.end(), RegimentId{});
    if (!coarse_groups_.empty() && std::none_of(coarse_groups_.begin(), coarse_groups_.end(),
            [](const auto &group) { return group.can_contact; }))
        return;
    const SpatialIndex *final = nullptr;
    // The swept grid still contains any casualties or suspended figures that left it during movement.
    // A positive starting radius identifies a figure indexed by the constructor.
    if (positions && world_.magic_effects.empty() &&
        std::ranges::all_of(world_.units, [&](const UnitState &unit) {
            const auto *regiment = Regiment(unit);
            return unit.alive == (BodyRadius(unit) > 0.f) &&
                (!regiment || regiment->id == unit.regiment);
        })) {
        const auto &index = positions->Index();
        if (positions->FinitePositions())
            final = &index;
    }
    std::vector<float> nearest(opponents_.size(), std::numeric_limits<float>::max());
    // A soldier cut off from the parent line can still fight personally. If
    // the rest of both regiments have already pulled apart, that duel must
    // not keep their formation anchors frozen.
    enum class ContactPosture : uint8_t { Detached, InLine, Closing };
    std::vector<ContactPosture> posture(world_.units.size());
    for (const auto &r : world_.regiments) {
        if (!coarse_groups_.empty() && !coarse_groups_[&r - world_.regiments.data()].can_contact)
            continue;
        const auto footprint = Footprint(r);
        const auto forward = Forward(r.pose.yaw);
        const auto right = Right(r.pose.yaw);
        const float margin = std::max(.8f, r.formation.spacing_m);
        for (const auto id : r.units) {
            const auto *unit = FindUnit(world_, id);
            if (!unit || !unit->alive || unit->skirmisher || unit->skirmisher_returning)
                continue;
            const auto relative = unit->pose.position - r.pose.position;
            const float depth = Dot(relative, forward);
            const float edge = footprint.depth_m * .5f + margin;
            if (depth < -edge || std::abs(Dot(relative, right)) > footprint.width_m * .5f + margin)
                continue;
            if (depth <= edge)
                posture[UnitIndex(*unit)] = ContactPosture::InLine;
            else if (depth <= edge + margin && world_.scenario.rules.sustained_melee && IsAttacking(r.ai_action) &&
                     IsHorseCavalry(*unit) && IsFormationFrontRank(r, *unit))
                posture[UnitIndex(*unit)] = ContactPosture::Closing;
        }
    }
    const float platform_reach = max_platform_radius_ > 0.f
        ? max_platform_radius_ + max_radius_ + PlatformMeleeMargin + PlatformContactMargin : 0.f;
    for (const auto &u : world_.units) {
        if (!u.alive || !u.regiment)
            continue;
        const auto source = UnitIndex(u);
        const auto &r = *Regiment(u);
        const auto regiment_index = &r - world_.regiments.data();
        if (!coarse_groups_.empty() && !coarse_groups_[unit_groups_[source]].can_contact)
            continue;
        const auto source_posture = posture[source];
        const bool large_source = HasLargeMeleeBody(u);
        const float weapon_range = u.archer ? DaggerWeapon(u).range : u.weapon.range;
        // Stay in contact while the front readjusts just outside a weapon's reach.
        const float reach = std::min(std::max(weapon_range, radii_[source] + max_radius_) +
                                         r.formation.spacing_m * ContactSpacingMargin, 4.f);
        const float search = std::max(reach, platform_reach);
        const float swept_radius = search + max_step_ + shove_margin_;
        const auto center = Ground(u.pose.position);
        const float final_radius = std::max(search, weapon_range + PlatformContactMargin);
        const bool use_final = final && swept_radius > 0.f && swept_radius <= 12.f && final_radius <= 12.f &&
            std::abs(center.x) <= 32768.f && std::abs(center.y) <= 32768.f;
        Vec3 first_cell, past_last_cell;
        if (use_final) {
            // Pad the final bound for float distance rounding and cell boundaries. At this scale
            // the swept 2 m query visits a rectangle, whose exact bounds can be tested below.
            constexpr float RoundoffMargin = .02f;
            const auto cell_edge = [](float edge) { return std::floor(edge * .5f) * 2.f; };
            first_cell = {cell_edge(center.x - swept_radius), cell_edge(center.y - swept_radius), 0.f};
            past_last_cell = {cell_edge(center.x + swept_radius) + 2.f, cell_edge(center.y + swept_radius) + 2.f, 0.f};
            final->QueryEnemyRadiusPayloadsUnorderedInto(center, final_radius + RoundoffMargin, nearby_, r.team);
        } else {
            // Contact flags only accumulate, and both opponent choices have an explicit ID tie-break.
            Neighbors(u.pose.position, search, r.team, false);
        }
        for (auto index : nearby_) {
            if (use_final) {
                // Keep the original swept-neighborhood eligibility, including the start position.
                const auto point = start_[index];
                const auto delta = point - center;
                if (!(point.x >= first_cell.x && point.x < past_last_cell.x &&
                      point.y >= first_cell.y && point.y < past_last_cell.y &&
                      double(delta.x) * delta.x + double(delta.y) * delta.y <= double(swept_radius) * swept_radius))
                    continue;
            }
            const auto *opponent = unit_regiments_[index];
            if (!opponent || FlightSeparates(r, *opponent))
                continue;
            const auto &other = world_.units[index];
            const auto target_posture = posture[index];
            // Front riders closing against cavalry keep formation contact while the
            // anchor is stopped behind them. Routed opponents still open the lane.
            const bool personal = (source_posture != ContactPosture::InLine ||
                target_posture != ContactPosture::InLine) &&
                (source_posture == ContactPosture::Detached || target_posture == ContactPosture::Detached ||
                 r.panic || opponent->panic || !IsHorseCavalry(u) || !IsHorseCavalry(other));
            if (personal && personal_contact_[source] && personal_contact_[index])
                continue;
            const float distance = MeleeStrikeDistance(world_, u, other);
            const float pair_reach = large_source || HasLargeMeleeBody(other)
                ? std::max(reach, MeleeReach(u, other, weapon_range) + PlatformContactMargin) : reach;
            if (distance > pair_reach)
                continue;
            if (personal) {
                // A detached or straggling soldier can defend itself without stopping the main body.
                if (FortressMeleePath(world_, u.pose.position, other.pose.position)) {
                    personal_contact_[source] = true;
                    personal_contact_[index] = true;
                }
                continue;
            }
            const auto opposite = opponent - world_.regiments.data();
            const auto improves = [&](size_t i, RegimentId id) {
                return distance < nearest[i] || (distance == nearest[i] && id < opponents_[i]);
            };
            const bool improves_us = improves(regiment_index, opponent->id);
            const bool improves_them = improves(opposite, r.id);
            // Once both regiments are engaged, only a better opponent can change either result.
            if ((improves_us || improves_them || !engaged_[regiment_index] || !engaged_[opposite]) &&
                FortressMeleePath(world_, u.pose.position, other.pose.position)) {
                engaged_[regiment_index] = engaged_[opposite] = true;
                if (improves_us) {
                    nearest[regiment_index] = distance;
                    opponents_[regiment_index] = opponent->id;
                }
                if (improves_them) {
                    nearest[opposite] = distance;
                    opponents_[opposite] = r.id;
                }
            }
        }
    }
}

bool LocalMelee::DaggerDrawn(const UnitState &u) const {
    if (!u.alive || !u.archer || !u.regiment)
        return false;
    return personal_contact_[UnitIndex(u)] || (!u.skirmisher && Engaged(*Regiment(u)));
}

bool LocalMelee::CanAcquire(const UnitState &u) const {
    if (coarse_groups_.empty() || coarse_groups_[unit_groups_[UnitIndex(u)]].can_acquire)
        return true;
    // Ladder and tower movement runs after the broad phase. A fresh arrival
    // can acquire immediately using its actual deck position.
    const auto point = u.pose.position;
    return world_.scenario.fortress && point.z > world_.scenario.fortress->center.z &&
        FortressDeckMeleePath(world_, point, point);
}

float LocalMelee::ForwardMovement(const UnitState &unit, Vec3 forward) const {
    return Dot(unit.pose.position - start_[UnitIndex(unit)], forward);
}

std::optional<float> LocalMelee::ChargePace(const UnitState &unit, const RegimentState &regiment) const {
    // The positive floor for a movement tick keeps an all-stationary battle
    // distinct from combat-only entry points that have no movement interval.
    if (max_step_ == 0.f)
        return std::nullopt;
    constexpr float TickSeconds = .05f;
    constexpr float ReferenceChargeSpeed = 5.f;
    const float stride = ReferenceChargeSpeed * TickSeconds;
    return std::clamp(ForwardMovement(unit, Forward(regiment.pose.yaw)) / stride, 0.f, 1.45f);
}

bool LocalMelee::RangedTargetAllowed(const UnitState &u, bool skirmisher_shooter) const {
    if (IsTimeSuspended(world_, u.regiment, u.id))
        return false;
    if (personal_contact_[UnitIndex(u)])
        return false;
    if (!u.regiment)
        return command::IsArmyStaffTarget(world_, u);
    if (u.skirmisher)
        return skirmisher_shooter || world_.scenario.rules.formed_fire_on_skirmishers;
    return !Engaged(*Regiment(u));
}

void LocalMelee::Refresh(World &w) {
    Refresh(w, nullptr);
}

void LocalMelee::Refresh(World &w, FinalGroundIndex *positions) {
    // Keep the start-of-step index for swept collision. The max movement margin finds
    // bodies inside that index even after they have advanced to their new positions.
    if (const auto &fort = w.scenario.fortress) {
        for (const auto &unit : w.units) {
            const auto point = unit.pose.position;
            if (!unit.alive || point.z <= fort->center.z || BodyRadius(unit) <= 0.f)
                continue;
            const auto travel = Ground(point - start_[UnitIndex(unit)]);
            if (Dot(travel, travel) > max_step_ * max_step_)
                max_step_ = Length(travel);
        }
    }
    DetectContact(positions);
    const Tick now = w.tick + 1;
    for (auto &r : w.regiments) {
        const bool engaged = Engaged(r);
        if (w.scenario.rules.regiment_tactics) {
            if (engaged) {
                r.melee_opponent = opponents_[&r - w.regiments.data()];
                r.separate_since = 0;
            } else if (r.melee_engaged) {
                r.separate_since = w.tick + 1;
                r.contact_end_tick = w.tick + 1;
                r.decision_tick = 0;
            }
            if (w.scenario.rules.sustained_melee) {
                if (engaged) {
                    if (!r.melee_contact_since)
                        r.melee_contact_since = now;
                    r.melee_recovery_until = 0;
                    r.fatigue = std::min(1.f, r.fatigue + .00175f * ContactLooseness(ContactDuration(r, now)));
                } else {
                    if (r.melee_recovery_until <= now)
                        r.melee_recovery_until = 0;
                    const auto duration = ContactDuration(r, now);
                    if (duration >= SustainedContactTicks) {
                        r.fatigue = std::min(1.f, r.fatigue + .14f + .0005f * float(std::min(duration, Tick{120})));
                        if (!r.panic)
                            r.melee_recovery_until = now + std::clamp(duration / 3, Tick{18}, Tick{34});
                    }
                    r.melee_contact_since = 0;
                }
            }
        }
        r.melee_engaged = engaged;
    }
    for (auto &u : w.units) {
        u.dagger_drawn = DaggerDrawn(u);
        const auto *r = Regiment(u);
        if (!u.skirmisher && (!r || !HoldsContact(*r) || !Engaged(*r))) {
            u.bypassing = false;
            u.contact_travel = {};
        }
        if (!u.alive || !u.bypassing || u.skirmisher || u.skirmisher_returning ||
            u.control == ControlMode::PlayerControlled) {
            u.melee_bypass_retry_tick = 0;
            u.melee_bypass_side = 0;
        }
    }
}

bool AllowsPresenceMeleeRecovery(const World &w, const RegimentState &regiment) {
    const Tick now = w.tick + 1;
    return IsRecoveringFromMelee(w, regiment) && regiment.contact_end_tick &&
        regiment.contact_end_tick < now && regiment.melee_recovery_until > now;
}

void AdvanceOfficerMeleeRecovery(World &w) {
    const auto presence = GetOfficerPresence(w);
    if (!presence.regiment)
        return;
    auto &regiment = *FindRegiment(w, presence.regiment);
    const Tick now = w.tick + 1;
    if (!AllowsPresenceMeleeRecovery(w, regiment))
        return;
    // At full strength the regiment earns three extra recovery ticks every
    // twenty steps. The contact-end tick anchors the cadence even if control
    // changes. The existing deadline records progress already earned.
    const auto phase = (now - regiment.contact_end_tick - 1) % PresenceRecoveryPeriod;
    if ((phase + 1) * PresenceExtraRecoveryTicks / PresenceRecoveryPeriod !=
            phase * PresenceExtraRecoveryTicks / PresenceRecoveryPeriod &&
        DisciplineTest(w, regiment, presence.strength, 0x5245464f524dull)) {
        --regiment.melee_recovery_until;
        if (regiment.melee_recovery_until == now)
            regiment.melee_recovery_until = 0;
    }
}

size_t LocalMelee::UnitIndex(const UnitState &u) const {
    return static_cast<size_t>(&u - world_.units.data());
}

const RegimentState *LocalMelee::Regiment(const UnitState &u) const {
    return unit_regiments_[UnitIndex(u)];
}

int32_t LocalMelee::Team(const UnitState &u) const {
    const auto *r = Regiment(u);
    return r ? r->team : u.independent_team;
}

float LocalMelee::BodyRadius(const UnitState &unit) const {
    return radii_[UnitIndex(unit)];
}

std::vector<std::pair<Vec3, float>> LocalMelee::GroundBodiesNear(Vec3 point, float range,
                                                               RegimentId excluding) const {
    Neighbors(point, range + max_radius_, {}, false);
    std::vector<std::pair<Vec3, float>> bodies;
    for (const auto i : nearby_) {
        const auto &unit = world_.units[i];
        if (unit.alive && unit.regiment != excluding && std::abs(unit.pose.position.z - point.z) <= 1.8f)
            bodies.emplace_back(unit.pose.position, radii_[i]);
    }
    return bodies;
}

float MeleeStrikeDistance(const World &world, const UnitState &first, const UnitState &second) {
    if (first.pose.position.z == second.pose.position.z)
        return Distance(first.pose.position, second.pose.position);
    const auto *rider = &first;
    const auto *grounded = &second;
    if (rider->pose.position.z < grounded->pose.position.z)
        std::swap(rider, grounded);
    if (rider->pose.position.z == FlightHeight(FlightAltitude::Low) &&
        grounded->pose.position.z == FlightHeight(FlightAltitude::Ground) &&
        rider->troop == UnitTroop::Mounted) {
        const auto *regiment = FindRegiment(world, rider->regiment);
        if (regiment && UsesPegasusMelee(world, *regiment))
            return Distance(Ground(first.pose.position), Ground(second.pose.position));
    }
    return Distance(first.pose.position, second.pose.position);
}

float LocalMelee::MeleeReach(const UnitState &attacker, const UnitState &defender,
                            float weapon_range) const {
    if (!HasLargeMeleeBody(attacker) && !HasLargeMeleeBody(defender))
        return weapon_range;
    // Weapon range is measured at the center for ordinary fighters. Large animals and engines
    // can engage or be struck from outside their footprint.
    return std::max(weapon_range, BodyRadius(attacker) + BodyRadius(defender) + PlatformMeleeMargin);
}

bool LocalMelee::Engaged(const RegimentState &r) const {
    return engaged_[&r - world_.regiments.data()];
}

bool LocalMelee::InMeleeContact(const RegimentState &r) const {
    return Engaged(r) || std::ranges::any_of(r.units, [&](UnitId id) {
        const auto *unit = FindUnit(world_, id);
        return unit && personal_contact_[UnitIndex(*unit)];
    });
}

bool LocalMelee::CanYieldForOfficer(const RegimentState &r) const {
    if (!passing_officer_ || Team(*passing_officer_) != r.team)
        return false;
    if (!passing_officer_->regiment || passing_officer_->regiment == r.id)
        return true;
    if (passing_officer_->troop == UnitTroop::Mounted || r.wall_detachment || r.fortress_transit)
        return false;
    // Limit temporary file opening to the nearby regiment being crossed.
    const auto size = Footprint(r);
    const float reach = officer_lookahead_ + officer_clearance_radius_ + r.formation.spacing_m;
    const auto offset = r.pose.position - start_[UnitIndex(*passing_officer_)];
    return std::abs(offset.z) < 1.8f &&
        std::abs(Dot(offset, Forward(r.pose.yaw))) <= .5f * size.depth_m + reach &&
        std::abs(Dot(offset, Right(r.pose.yaw))) <= .5f * size.width_m + reach;
}

Vec3 LocalMelee::OfficerClearanceGoal(const UnitState &u, const RegimentState &r) const {
    const auto slot = u.slot.position;
    if (u.platform != BattlePlatform::None)
        return slot;
    const auto officer_start = start_[UnitIndex(*passing_officer_)];
    const auto offset = slot - officer_start;
    const float radius = BodyRadius(u);
    const float clearance = radius + officer_clearance_radius_ + .08f;
    const float ahead = Dot(offset, officer_heading_);
    if (ahead < -clearance || ahead > officer_lookahead_ + clearance)
        return slot;

    const Vec3 side{-officer_heading_.y, officer_heading_.x, 0.f};
    const float lateral = Dot(offset, side);
    // Give the closest file room to sidestep even when its neighboring files are tight.
    const float falloff = std::clamp(1.f - 2.f * radius / r.formation.spacing_m, .15f, .5f);
    const float shift = clearance - std::abs(lateral) * falloff;
    if (shift <= 0.f)
        return slot;
    const float choice = std::abs(lateral) > .02f ? lateral
        : Dot(start_[UnitIndex(u)] - officer_start, side);
    return slot + side * (choice < 0.f ? -shift : shift);
}

void LocalMelee::Neighbors(Vec3 p, float range, std::optional<int32_t> excluded_team, bool ordered) const {
    if (!unindexed_.empty()) {
        index_.Rebuild(unindexed_);
        unindexed_.clear();
    }
    const float search_radius = range + max_step_ + shove_margin_;
    if (ordered)
        index_.QueryRadiusPayloadsInto(Ground(p), search_radius, nearby_, excluded_team);
    else if (excluded_team)
        index_.QueryEnemyRadiusPayloadsUnorderedInto(Ground(p), search_radius, nearby_, *excluded_team);
    else
        index_.QueryRadiusPayloadsUnorderedInto(Ground(p), search_radius, nearby_);
}

bool LocalMelee::ClearMove(const UnitState &u, Vec3 destination) const {
    const size_t i = UnitIndex(u);
    const auto from = start_[i];
    Neighbors(from, Length(Ground(destination - from)) + radii_[i] + max_radius_);
    return ClearMove(u, destination, nearby_);
}

bool LocalMelee::ClearMove(const UnitState &u, Vec3 destination,
                           std::span<const size_t> neighbors, const UnitState **blocker, bool yield_rout,
                           RegimentId translated_regiment, float reform_clearance,
                           std::span<const RegimentEscort> escorts) const {
    const size_t i = UnitIndex(u);
    const Vec3 from = start_[i];
    const Vec3 travel = Ground(destination - from);
    const auto *regiment = world_.scenario.rules.regiment_tactics && world_.scenario.rules.individual_rout
        ? Regiment(u) : nullptr;
    size_t first_blocker = world_.units.size();
    for (auto j : neighbors) {
        if (j == i || j >= first_blocker)
            continue;
        const auto &other = world_.units[j];
        // A shared translation leaves the clearance between its own members unchanged.
        if (translated_regiment && other.regiment == translated_regiment)
            continue;
        // A soldier on the gate roof does not occupy the doorway below.
        const auto *our_regiment = unit_regiments_[i];
        const auto *their_regiment = unit_regiments_[j];
        const bool flying = (our_regiment && our_regiment->flight_capable) ||
                            (their_regiment && their_regiment->flight_capable);
        const float elevation_gap = std::abs(from.z - start_[j].z);
        if ((world_.scenario.fortress && elevation_gap > 1.8f) || (flying && elevation_gap > 2.5f) ||
            HighFlightPair(u, our_regiment, from.z, other, their_regiment, start_[j].z))
            continue;
        if (regiment && regiment->panic && Team(other) == regiment->team &&
            other.control != ControlMode::PlayerControlled && other.platform == BattlePlatform::None) {
            const auto *other_regiment = unit_regiments_[j];
            const bool separate_line = other.regiment != u.regiment &&
                (!regiment->individual_routing || !other_regiment || !other_regiment->individual_routing);
            if (separate_line || yield_rout)
                continue;
        }
        const Vec3 gap = Ground(from - start_[j]);
        const Vec3 relative = travel - Ground(other.pose.position - start_[j]);
        const float relative_squared = Dot(relative, relative);
        const float t = relative_squared > 0.f
                            ? std::clamp(-Dot(gap, relative) / relative_squared, 0.f, 1.f)
                            : 0.f;
        const Vec3 nearest = gap + relative * t;
        float radius = radii_[i] + radii_[j];
        if (reform_clearance < 1.f && other.regiment == u.regiment && IsReformingMember(other) &&
            Length(Ground(other.slot.position - u.slot.position)) >= radius &&
            !IsTimeSuspended(world_, other.regiment, other.id)) {
            const bool clear_post = Length(Ground(other.pose.position - u.slot.position)) >= radius;
            // Staff on their escort station, or holding the post we are trying
            // to occupy, keep full clearance. Moving staff can pass on the way.
            const bool crossing_escort = clear_post && Length(other.contact_travel) > .01f;
            if ((clear_post || Length(Ground(destination - u.slot.position)) > .06f) &&
                (crossing_escort || !FindRegimentEscort(escorts, other.id)))
                radius *= reform_clearance;
        }
        // Imported layouts can already overlap. A move may increase their clearance.
        if (Dot(nearest, nearest) + 1e-6f < std::min(radius * radius, Dot(gap, gap))) {
            if (!blocker)
                return false;
            // Unit storage is ID-sorted. Preserve the original blocker for bypass decisions.
            first_blocker = j;
        }
    }
    if (first_blocker == world_.units.size())
        return true;
    *blocker = &world_.units[first_blocker];
    return false;
}

std::optional<Vec3> LocalMelee::BypassAlliedBody(const UnitState &u, const UnitState &blocker, Vec3 from,
                                              Vec3 travel, float speed, float dt, bool refiling, bool command_files) const {
    const auto *regiment = Regiment(u);
    if (!regiment || Team(blocker) != regiment->team)
        return std::nullopt;
    const bool same_formation = blocker.regiment == u.regiment;
    const bool command_row = refiling && command_files;
    const bool passing_commander = command_row && blocker.id == world_.controlled;
    const bool own_detour = refiling && same_formation && (IsReformingMember(blocker) || passing_commander);
    const bool changing_ranks = regiment->rank_layout != RankPriority::Automatic &&
        regiment->formation.shape == FormationShape::Rectangle && u.control == ControlMode::FormationControlled &&
        !u.skirmisher && !u.skirmisher_returning;
    const bool closing_own_ranks = same_formation &&
        (changing_ranks || UsesAlliedGroundPassage(world_, *regiment, true)) &&
        Distance(u.slot.position, u.pose.position) > regiment->formation.spacing_m * .55f;
    const auto blocker_travel = Ground(blocker.slot.position - blocker.pose.position);
    const auto march = Ground(travel);
    const bool crossing_posts = Dot(blocker_travel, march) <
        -.2f * Length(blocker_travel) * Length(march);
    if (const auto *other = Regiment(blocker)) {
        const bool passing_ranks = !same_formation && UsesAlliedGroundPassage(world_, *regiment) &&
            RectanglesOverlap(regiment->pose, Footprint(*regiment), other->pose, Footprint(*other));
        if ((!world_.scenario.rules.regiment_tactics && !command_row) ||
            (blocker.control == ControlMode::PlayerControlled && !passing_commander) || blocker.platform != BattlePlatform::None ||
            u.platform != BattlePlatform::None || !HoldsContact(*regiment) || !HoldsContact(*other) ||
            regiment->melee_engaged || other->melee_engaged ||
            (!same_formation && !SeparatedFromLine(u, *regiment) && !SeparatedFromLine(blocker, *other) &&
             !passing_ranks) ||
            (same_formation && !own_detour && !closing_own_ranks && (!crossing_posts || Length(blocker_travel) < .10f ||
                                CanYieldForOfficer(*regiment))))
            return std::nullopt;
    }
    const auto separation = Ground(from - blocker.pose.position);
    const float length = Length(separation);
    const float clearance = BodyRadius(u) + BodyRadius(blocker) + .04f;
    // An occupied slot cannot be reached by circling. Keep it assigned and wait for clearance.
    // When the occupant has a different post, it can also leave by the opposite shoulder.
    const bool reciprocal = own_detour && crossing_posts && Length(blocker_travel) > .10f &&
        Length(Ground(u.slot.position - blocker.slot.position)) >= clearance;
    if (length < .001f || ((!same_formation || closing_own_ranks) && !reciprocal &&
                          Length(Ground(u.slot.position - blocker.pose.position)) < clearance))
        return std::nullopt;
    const float distance = Length(Ground(travel));
    const auto direction = Ground(travel) * (1.f / distance);
    const Vec3 tangent{-separation.y / length, separation.x / length, 0};
    const auto outward = Ground(u.slot.position - regiment->pose.position);
    const auto lateral = Vec3{-direction.y, direction.x, 0};
    const float stride = speed * dt;
    const float radius = BodyRadius(u);
    const auto terrain_clear = [&](Vec3 point) {
        if (const auto &bounds = world_.scenario.field_bounds;
            bounds && (std::abs(point.x) + radius > bounds->half_width_m ||
                       std::abs(point.y) + radius > bounds->half_height_m))
            return false;
        return UnitTerrainLimit(world_, from, point, radius) >= 1.f;
    };
    std::optional<Vec3> best;
    float best_progress = 0.f;
    float best_outside = 0.f;
    for (float side : {1.f, -1.f}) {
        const auto heading = tangent * side;
        const float outside_sign = std::copysign(1.f, Dot(lateral, heading));
        const auto clearance_point = blocker.pose.position + lateral * (outside_sign * clearance);
        if (!terrain_clear(clearance_point))
            continue;
        auto next = from + heading * stride;
        if (world_.scenario.hill)
            next = from + (next - from) * HillUphillSpeedMultiplier(*world_.scenario.hill, from, next, u.troop, speed);
        const float terrain = TerrainSpeedMultiplier(from, next, world_.scenario.obstacles, u.troop, speed);
        // The original collision query encloses this much motion in every direction.
        next = from + heading * std::min(distance, Distance(from, next) * terrain);
        const Vec3 step = next - from;
        if (Length(step) < .002f || !terrain_clear(next) || !ClearMove(u, next, nearby_))
            continue;
        const float progress = Dot(step, direction);
        const float outside = Dot(step, reciprocal ? lateral : outward);
        if (!best || progress > best_progress + .001f ||
            (std::abs(progress - best_progress) <= .001f && outside > best_outside)) {
            best = next;
            best_progress = progress;
            best_outside = outside;
        }
    }
    return best;
}

Vec3 LocalMelee::Constrain(const UnitState &u, Vec3 destination, float march_speed, float dt,
                         bool yield_rout) const {
    return Constrain(u, destination, march_speed, dt, yield_rout, {});
}

Vec3 LocalMelee::ConstrainSharedTranslation(const UnitState &u, Vec3 destination) const {
    return Constrain(u, destination, 0.f, 0.f, false, u.regiment);
}

Vec3 LocalMelee::ConstrainToPost(const UnitState &u, Vec3 destination, float speed, float dt,
                               std::span<const RegimentEscort> escorts, bool command_files) const {
    return Constrain(u, destination, speed, dt, false, {}, true, escorts, command_files);
}

Vec3 LocalMelee::Constrain(const UnitState &u, Vec3 destination, float march_speed, float dt,
                          bool yield_rout, RegimentId translated_regiment, bool refiling,
                          std::span<const RegimentEscort> escorts, bool command_files) const {
    const Vec3 from = start_[UnitIndex(u)];
    if (!coarse_groups_.empty() && coarse_groups_[unit_groups_[UnitIndex(u)]].clear_march)
        return destination;
    if (destination == from)
        return from;
    const auto travel = destination - from;
    const float distance = Length(Ground(travel));
    const bool can_bypass = march_speed > 0.f && dt > 0.f && distance > .001f;
    Neighbors(from, distance + radii_[UnitIndex(u)] + max_radius_, {}, false);
    const UnitState *blocker = nullptr;
    if (ClearMove(u, destination, nearby_, can_bypass ? &blocker : nullptr, yield_rout, translated_regiment))
        return destination;
    const auto *formation = Regiment(u);
    refiling = refiling && blocker && formation && blocker->regiment == u.regiment &&
        formation->formation.shape == FormationShape::Rectangle && IsReformingMember(u) &&
        !formation->flight_capable && !formation->wall_detachment && !formation->fortress_transit &&
        !formation->loose_skirmish;
    // Independent enemies do not lock the regiment's anchor. A halted
    // formation may still have a file in personal contact with one.
    refiling = refiling && std::ranges::none_of(nearby_, [&](size_t i) {
        return Team(world_.units[i]) != formation->team;
    });
    const bool open_pair = refiling && formation->units.size() == 2;
    if (blocker && formation && !open_pair && blocker->regiment == u.regiment && !translated_regiment &&
        world_.scenario.rules.regiment_tactics && HoldsContact(*formation) && !formation->melee_engaged &&
        !formation->wall_detachment && !formation->fortress_transit && !formation->flight_capable &&
        u.control == ControlMode::FormationControlled && !u.skirmisher && !u.skirmisher_returning &&
        u.troop != UnitTroop::Mounted && !HasLargeMeleeBody(u) && !u.time_skiff) {
        const auto to_post = Ground(u.slot.position - from);
        const float gap = Length(to_post);
        const bool changing_rank_priority = formation->rank_layout != RankPriority::Automatic &&
            formation->formation.shape == FormationShape::Rectangle;
        const bool rejoining = world_.scenario.rules.sustained_melee && formation->order &&
            formation->order->status == OrderStatus::Completed && UsesAlliedGroundPassage(world_, *formation, true);
        if ((changing_rank_priority || rejoining) && gap > .18f && Dot(to_post, Ground(travel)) > .95f * gap * distance &&
            UnitTerrainLimit(world_, from, destination, BodyRadius(u)) >= 1.f &&
            UnitTerrainLimit(world_, u.slot.position, u.slot.position, BodyRadius(u)) >= 1.f) {
            std::vector<size_t> solid_bodies;
            solid_bodies.reserve(nearby_.size());
            for (const auto i : nearby_) {
                const auto &other = world_.units[i];
                const float clearance = BodyRadius(u) + radii_[i];
                // Narrowly yield while passing through our own rank towards a distinct
                // vacant post. Every figure outside our own formation stays solid.
                if (other.regiment != u.regiment || other.control != ControlMode::FormationControlled ||
                    other.skirmisher || other.skirmisher_returning || other.troop == UnitTroop::Mounted ||
                    HasLargeMeleeBody(other) || other.time_skiff || FindRegimentEscort(escorts, other.id) ||
                    IsTimeSuspended(world_, other.regiment, other.id) ||
                    Length(Ground(other.pose.position - u.slot.position)) <= clearance ||
                    Length(Ground(other.slot.position - u.slot.position)) <= clearance)
                    solid_bodies.push_back(i);
            }
            if (ClearMove(u, destination, solid_bodies))
                return destination;
        }
    }
    const auto way_around = blocker
        ? BypassAlliedBody(u, *blocker, from, travel, march_speed, dt, refiling, command_files) : std::nullopt;
    if (way_around && (!refiling || open_pair || formation->formation.columns == 1 ||
                       Dot(Ground(*way_around - from), Ground(travel)) > .5f * distance * distance))
        return *way_around;
    // At rest, tightly packed ranks may leave less than a body width through
    // a file. Squeeze only along the return to a distinct post and keep every
    // other formation and ineligible figure at full clearance.
    if (refiling && !open_pair && !formation->march_corridor &&
        HoldsContact(*formation) && !formation->melee_engaged &&
        UnitTerrainLimit(world_, from, destination, BodyRadius(u)) >= 1.f &&
        UnitTerrainLimit(world_, u.slot.position, u.slot.position, BodyRadius(u)) >= 1.f &&
        ClearMove(u, destination, nearby_, nullptr, false, {}, .30f, escorts))
        return destination;
    if (way_around)
        return *way_around;
    if (blocker && u.regiment && blocker->regiment == u.regiment &&
        u.control == ControlMode::FormationControlled && !u.skirmisher && !u.skirmisher_returning) {
        const auto &regiment = *Regiment(u);
        if (regiment.rank_layout != RankPriority::Automatic &&
            regiment.formation.shape == FormationShape::Rectangle && !regiment.melee_engaged) {
            const auto to_slot = u.slot.position - from;
            const float remaining_depth = Dot(to_slot, Forward(u.slot.yaw));
            const auto side = Right(u.slot.yaw) * (remaining_depth > 0.f ? 1.f : -1.f);
            const float passing_lane = regiment.formation.spacing_m * .25f;
            const float sideways = passing_lane + Dot(to_slot, side);
            if (std::abs(remaining_depth) > passing_lane && sideways > .002f) {
                // The front and rear files pass on opposite sides of their original line.
                const auto step = from + side * std::min(distance, sideways);
                if (UnitTerrainLimit(world_, from, step, radii_[UnitIndex(u)]) >= 1.f &&
                    ClearMove(u, step, nearby_))
                    return step;
            }
        }
    }
    float clear = 0.f;
    float blocked = 1.f;
    for (int attempt = 0; attempt < 5; ++attempt) {
        const float fraction = (clear + blocked) * .5f;
        if (ClearMove(u, from + travel * fraction, nearby_, nullptr, yield_rout, translated_regiment))
            clear = fraction;
        else
            blocked = fraction;
    }
    return from + travel * clear;
}

bool LocalMelee::ClearStrike(const UnitState &u, const UnitState &target,
                            std::span<const size_t> neighbors) const {
    if (!FortressMeleePath(world_, u.pose.position, target.pose.position))
        return false;
    const auto *our_regiment = Regiment(u);
    const auto *their_regiment = Regiment(target);
    if (HighFlightPair(u, our_regiment, u.pose.position.z, target, their_regiment, target.pose.position.z) ||
        (((our_regiment && our_regiment->flight_capable) || (their_regiment && their_regiment->flight_capable)) &&
         std::abs(u.pose.position.z - target.pose.position.z) > 2.5f))
        return false;
    const bool on_deck = world_.scenario.fortress &&
        FortressDeckMeleePath(world_, u.pose.position, target.pose.position);
    const Vec3 line = Ground(target.pose.position - u.pose.position);
    const float length_squared = Dot(line, line);
    if (on_deck) {
        const float own_radius = our_regiment ? our_regiment->formation.body_radius_m : .25f;
        const float target_radius = their_regiment ? their_regiment->formation.body_radius_m : .25f;
        const float clearance = own_radius + target_radius - .001f;
        if (clearance > 0.f && length_squared < clearance * clearance)
            return false;
    }
    if (length_squared <= 1e-8f)
        return !on_deck;
    const auto *r = Regiment(u);
    const bool supporting_pike = world_.scenario.rules.regiment_tactics && r && IsSecondRankPike(u, *r) &&
        Dot(line, Forward(r->pose.yaw)) > .85f * std::sqrt(length_squared);
    const size_t source = UnitIndex(u), destination = UnitIndex(target);
    for (auto j : neighbors) {
        if (j == source || j == destination)
            continue;
        const auto &other = world_.units[j];
        if (on_deck && (!other.alive || std::abs(other.pose.position.z - u.pose.position.z) > .18f))
            continue;
        const Vec3 offset = Ground(other.pose.position - u.pose.position);
        const float t = Dot(offset, line) / length_squared;
        if (t <= 0.f || t >= 1.f)
            continue;
        const Vec3 side = offset - line * t;
        const float radius = radii_[j];
        if (Dot(side, side) < radius * radius) {
            // The second row can extend a sarissa past its own front spearman.
            if (supporting_pike && other.regiment == r->id && other.troop == UnitTroop::Spearman &&
                other.slot_index == u.slot_index - r->formation.columns && IsAtFormationPost(*r, other))
                continue;
            return false;
        }
    }
    return true;
}

const UnitState *LocalMelee::StrikeTarget(const UnitState &u, int32_t team) const {
    const float range = u.archer ? DaggerWeapon(u).range : u.weapon.range;
    const float search = max_platform_radius_ > 0.f
        ? std::max(range + max_radius_, max_platform_radius_ + max_radius_ + PlatformMeleeMargin)
        : range + max_radius_;
    Neighbors(u.pose.position, search, {}, false);
    const bool tactics = world_.scenario.rules.regiment_tactics;
    const auto *regiment = tactics ? Regiment(u) : nullptr;
    const auto *order = regiment && regiment->order && regiment->order->status == OrderStatus::Active &&
        IsAttacking(regiment->order->type) ? &*regiment->order : nullptr;
    std::pair<int, float> best;
    const UnitState *target = nullptr;
    for (auto index : nearby_) {
        const auto &other = world_.units[index];
        if (Team(other) == team || (tactics && IsTimeSuspended(world_, other.regiment, other.id)))
            continue;
        const float distance = MeleeStrikeDistance(world_, u, other);
        if (distance > MeleeReach(u, other, range))
            continue;
        const int priority = order && other.id == order->target_unit ? 0 :
            order && order->target_regiment && other.regiment == order->target_regiment ? 1 : 2;
        const auto *enemy = tactics ? Regiment(other) : nullptr;
        // Answer an enemy that can already hit us. A short reach still wins when
        // the nearer figure is significantly closer or named by an active order.
        const bool immediate = tactics && (!enemy || !enemy->panic) &&
            distance <= MeleeReach(other, u, other.archer ? DaggerWeapon(other).range : other.weapon.range);
        const auto rank = std::pair{priority, distance - (immediate ? .5f : 0.f)};
        // Without tactics, preserve the original payload order for exact ties.
        if ((!target || rank < best || (rank == best &&
             (tactics ? other.id < target->id : index < UnitIndex(*target)))) &&
            ClearStrike(u, other, nearby_)) {
            best = rank;
            target = &other;
        }
    }
    return target;
}

bool LocalMelee::CanStrike(const UnitState &u, const UnitState &target, float range) const {
    if (IsTimeSuspended(world_, u.regiment, u.id) || IsTimeSuspended(world_, target.regiment, target.id))
        return false;
    const float reach = MeleeReach(u, target, range);
    Neighbors(u.pose.position, reach + max_radius_);
    return ClearStrike(u, target, nearby_);
}

const UnitState *LocalMelee::ChariotSweepTarget(const UnitState &u, const RegimentState &r) const {
    const auto from = start_[UnitIndex(u)];
    const auto travel = Ground(u.pose.position - from);
    const float distance = Length(travel);
    if (distance < .14f || !r.cavalry_target || r.charge_runup_m < ChariotChargeRunupM ||
        TerrainForbidsCharge(from, u.pose.position, world_.scenario.obstacles, true))
        return nullptr;
    const auto direction = travel * (1.f / distance);
    const float reach = BodyRadius(u) + .58f;
    Neighbors(u.pose.position, reach + max_radius_ + distance, r.team);
    const UnitState *best = nullptr;
    float best_clearance = std::numeric_limits<float>::max();
    for (const auto i : nearby_) {
        const auto &target = world_.units[i];
        if (target.regiment != r.cavalry_target || target.platform != BattlePlatform::None)
            continue;
        const auto offset = Ground(target.pose.position - from);
        const float along = Dot(offset, direction);
        if (along < -.35f || along > distance + .35f)
            continue;
        const auto point = from + direction * std::clamp(along, 0.f, distance);
        const float clearance = Distance(point, target.pose.position) - BodyRadius(target);
        if (clearance <= reach && clearance < best_clearance &&
            UnitTerrainLimit(world_, point, target.pose.position, .002f) >= 1.f) {
            best_clearance = clearance;
            best = &target;
        }
    }
    return best;
}

bool LocalMelee::MoveTowards(UnitState &u, Vec3 goal, float step, float turn_dt,
                              bool allow_detour, bool *made_progress) const {
    const Vec3 from = u.pose.position;
    const Vec3 offset = Ground(goal - from);
    const float distance = Length(offset);
    if (distance < .01f || step <= 0.f)
        return false;
    const auto direct = offset * (1.f / distance);
    auto heading = direct;
    if (turn_dt > 0.f) {
        if (Length(u.contact_travel) > .01f) {
            const float current = std::atan2(u.contact_travel.y, u.contact_travel.x);
            const float wanted = std::atan2(heading.y, heading.x);
            const float turn_scale = world_.scenario.rules.regiment_tactics
                ? HorseCavalryTuning(u).turn_scale : 1.f;
            const float max_turn = 8.f * turn_dt * turn_scale;
            heading = Forward(current + std::clamp(std::remainder(wanted - current, 2.f * Pi),
                                                   -max_turn, max_turn));
            const auto *r = Regiment(u);
            if (world_.scenario.rules.sustained_melee && r && r->melee_engaged && HoldsContact(*r) &&
                u.troop != UnitTroop::Mounted && u.platform == BattlePlatform::None &&
                !u.skirmisher && !u.skirmisher_returning && Dot(heading, direct) <= 0.f)
                heading = direct;
        }
        u.contact_travel = heading;
    }
    const float stride = std::min(step, distance);
    // Terrain caps and road bonuses use the requested speed, including a screen's catch-up pace.
    const float terrain_speed = u.skirmisher && turn_dt > 0.f && step > u.speed * turn_dt
        ? step / turn_dt : u.speed;
    const auto step_in = [&](Vec3 direction) {
        auto next = from + direction * stride;
        if (world_.scenario.hill)
            next = from + (next - from) * HillUphillSpeedMultiplier(*world_.scenario.hill, from, next, u.troop,
                                                                   terrain_speed);
        const float speed_multiplier = TerrainSpeedMultiplier(from, next, world_.scenario.obstacles,
                                                              u.troop, terrain_speed);
        next = from + direction * std::min(distance, Distance(from, next) * speed_multiplier);
        const float terrain = UnitTerrainLimit(world_, from, next, radii_[UnitIndex(u)]);
        return Constrain(u, from + (next - from) * terrain);
    };
    auto destination = step_in(heading);
    if (allow_detour && Distance(from, destination) < stride * .45f) {
        // Test short diagonal steps around a body before giving up on the goal.
        // Use the same swept body and terrain checks as for normal movement.
        const float yaw = std::atan2(heading.y, heading.x);
        const float preferred_side = Dot(direct, Right(yaw)) < 0.f ? -1.f : 1.f;
        float progress = Dot(destination - from, direct);
        for (const float side : {preferred_side, -preferred_side}) {
            const auto direction = Forward(yaw + side * 1.05f);
            if (Dot(direction, direct) <= .05f)
                continue;
            const auto candidate = step_in(direction);
            const float candidate_progress = Dot(candidate - from, direct);
            if (candidate_progress > progress + .002f) {
                progress = candidate_progress;
                destination = candidate;
                u.contact_travel = direction;
            }
        }
    }
    if (Distance(from, destination) < .001f)
        return false;
    if (made_progress)
        *made_progress = Dot(destination - from, direct) >= .2f * stride;
    Face(u, destination);
    u.pose.position = destination;
    return true;
}

float LocalMelee::FightingDistance(const UnitState &u, const UnitState &target) const {
    const float bodies = BodyRadius(u) + BodyRadius(target);
    const float range = MeleeReach(u, target, u.archer ? DaggerWeapon(u).range : u.weapon.range);
    const float margin = std::clamp((range - bodies) * .5f, 0.f, .08f);
    return std::max(bodies + margin, range * .65f);
}

const UnitState *LocalMelee::WindupTarget(const UnitState &u) const {
    return FindUnit(world_, windup_targets_[UnitIndex(u)]);
}

bool LocalMelee::HoldForWindup(UnitState &u) const {
    const auto *target = WindupTarget(u);
    if (!target)
        return false;
    Face(u, target->pose.position);
    return true;
}

void LocalMelee::FaceNearbyContact(UnitState &u, const RegimentState &r) const {
    if (!world_.scenario.rules.sustained_melee || u.troop == UnitTroop::Mounted ||
        u.platform != BattlePlatform::None)
        return;
    const float range = std::clamp(3.f * r.formation.spacing_m, 4.f, 6.f);
    Neighbors(u.pose.position, range, r.team);
    const UnitState *nearest = nullptr;
    float best = range * range;
    for (const auto index : nearby_) {
        const auto &target = world_.units[index];
        const auto offset = Ground(target.pose.position - u.pose.position);
        const float distance = Dot(offset, offset);
        if (distance < best && UnitTerrainLimit(world_, u.pose.position, target.pose.position, .002f) >= 1.f) {
            nearest = &target;
            best = distance;
        }
    }
    if (nearest)
        Face(u, nearest->pose.position);
    else
        u.pose.yaw = r.pose.yaw;
}

const UnitState *LocalMelee::EnemyAhead(const UnitState &u, const RegimentState &r,
                                      const Pose &lane, bool adjacent_lanes) const {
    const float range = u.archer ? DaggerWeapon(u).range : u.weapon.range;
    const float search = std::clamp(range + 3.f * r.formation.spacing_m, 3.5f, 8.f);
    const float width = adjacent_lanes ? std::max(1.6f, 2.1f * r.formation.spacing_m)
                                       : std::max(.55f, .75f * r.formation.spacing_m);
    const auto forward = Forward(lane.yaw);
    const auto right = Right(lane.yaw);
    Neighbors(u.pose.position, search, r.team);
    const UnitState *nearest = nullptr;
    float best = search;
    for (auto index : nearby_) {
        const auto &other = world_.units[index];
        if (std::abs(Dot(other.pose.position - lane.position, right)) > width)
            continue;
        const auto offset = other.pose.position - u.pose.position;
        const float distance = Length(offset);
        if (Dot(offset, forward) < -.25f || distance >= best ||
            UnitTerrainLimit(world_, u.pose.position, other.pose.position, .002f) < 1.f)
            continue;
        best = distance;
        nearest = &other;
    }
    return nearest;
}

bool LocalMelee::CanCloseAssaultGap(const RegimentState &r) const {
    if (!world_.scenario.rules.regiment_tactics || !IsAttacking(r.ai_action) || !r.ai_target ||
        r.disordered || r.braced || HasOutwardRanks(r.formation.shape) || r.formation.shape == FormationShape::Testudo)
        return false;
    // Range orders and firing lines retain their chosen distance from the target.
    if (r.ai_action != OrderType::MeleeAssault &&
        (UsesMountedBowSkirmish(world_, r) ||
         (UsesLinearInfantry(world_, r) && IsLinearFiringLine(r)) ||
         std::ranges::none_of(r.units, [&](UnitId id) {
            const auto *unit = FindUnit(world_, id);
            return unit && !unit->archer && !IsSiegeEngine(unit->platform);
        })))
        return false;
    const auto size = Footprint(r);
    const auto forward = Forward(r.pose.yaw);
    const auto right = Right(r.pose.yaw);
    const auto centre = r.pose.position + forward * (.5f * size.depth_m);
    const float width = .5f * size.width_m;
    Neighbors(centre, std::hypot(width + r.formation.spacing_m, AssaultGapReach), r.team);
    return std::ranges::any_of(nearby_, [&](size_t index) {
        const auto &unit = world_.units[index];
        if (unit.regiment != r.ai_target || unit.skirmisher || unit.skirmisher_returning)
            return false;
        const auto offset = unit.pose.position - centre;
        const float depth = Dot(offset, forward);
        const float flank = Dot(offset, right);
        if (depth < -.5f * size.depth_m || depth > AssaultGapReach ||
            std::abs(flank) > width + r.formation.spacing_m)
            return false;
        const auto front = centre + right * std::clamp(flank, -width, width);
        return UnitTerrainLimit(world_, front, unit.pose.position, .002f) >= 1.f;
    });
}

std::optional<LocalMelee::OpposingFront>
LocalMelee::FindOpposingFront(const RegimentState &r, size_t columns) const {
    const auto forward = Forward(r.pose.yaw);
    const auto right = Right(r.pose.yaw);
    const auto centre = (r.slots.front().position + r.slots[columns - 1].position) * .5f;
    const float half_width = float(columns - 1) * r.formation.spacing_m * .5f;
    const float reach = std::clamp(4.f * r.formation.spacing_m, 3.5f, 7.f);
    const RegimentState *opponent = nullptr;
    float nearest = std::numeric_limits<float>::max();
    Neighbors(centre, std::hypot(half_width + r.formation.spacing_m, reach), r.team);
    for (auto index : nearby_) {
        const auto &unit = world_.units[index];
        if (!unit.regiment || unit.skirmisher || unit.skirmisher_returning)
            continue;
        const auto offset = start_[UnitIndex(unit)] - centre;
        const float depth = Dot(offset, forward);
        const float lateral = Dot(offset, right);
        if (depth < -r.formation.spacing_m || depth > reach ||
            std::abs(lateral) > half_width + r.formation.spacing_m)
            continue;
        const auto lane = centre + right * std::clamp(lateral, -half_width, half_width);
        const float distance = Distance(lane, start_[UnitIndex(unit)]);
        if (distance >= nearest ||
            UnitTerrainLimit(world_, lane, start_[UnitIndex(unit)], .002f) < 1.f)
            continue;
        nearest = distance;
        opponent = Regiment(unit);
    }
    if (!opponent)
        return {};
    const float extreme = std::numeric_limits<float>::max();
    OpposingFront bounds{extreme, -extreme, extreme, -extreme,
                         opponent->formation.body_radius_m};
    for (auto id : opponent->units) {
        const auto *unit = FindUnit(world_, id);
        if (!unit || !unit->alive || unit->skirmisher || unit->skirmisher_returning)
            continue;
        const auto position = start_[UnitIndex(*unit)];
        const float depth = Dot(position, forward);
        const float lateral = Dot(position, right);
        bounds.near_depth = std::min(bounds.near_depth, depth);
        bounds.far_depth = std::max(bounds.far_depth, depth);
        bounds.min_lateral = std::min(bounds.min_lateral, lateral);
        bounds.max_lateral = std::max(bounds.max_lateral, lateral);
        bounds.body_radius = std::max(bounds.body_radius, BodyRadius(*unit));
    }
    return bounds;
}

bool LocalMelee::AdvanceWing(UnitState &u, const RegimentState &r, const Pose &lane,
                             const OpposingFront &front, float dt, float looseness, float wing) const {
    const auto forward = Forward(lane.yaw);
    const auto right = Right(lane.yaw);
    const float lateral = Dot(lane.position, right);
    const float side = wing != 0.f ? wing : lateral < front.min_lateral ? -1.f : 1.f;
    const float edge = side < 0.f ? front.min_lateral : front.max_lateral;
    const float overhang = (lateral - edge) * side;
    const float spacing = r.formation.spacing_m;
    const float radius = radii_[UnitIndex(u)];
    const float clearance = radius + front.body_radius + .18f;
    const float shoulder = front.near_depth + std::clamp(.75f * overhang + looseness, .5f,
                                  std::max(.6f, front.far_depth - front.near_depth + looseness));
    const auto waypoint = forward * shoulder + right * (edge + side * clearance) +
                          Vec3{0.f, 0.f, lane.position.z};
    const float leash = std::clamp(4.5f * spacing, 4.f, 7.f) + 1.5f * looseness;
    if (overhang < (.55f - .85f * looseness) * spacing || Distance(lane.position, waypoint) > leash ||
        Distance(lane.position, u.pose.position) > leash ||
        UnitTerrainLimit(world_, u.pose.position, waypoint, radius) < 1.f)
        return false;

    const auto *target = StrikeTarget(u, r.team);
    u.bypassing = true;
    if ((!target || Dot(u.pose.position, forward) < shoulder - .20f) &&
        MoveTowards(u, waypoint, u.speed * dt, dt, true))
        return true;
    if (!target)
        return false;
    Face(u, target->pose.position);
    return true;
}

const UnitState *LocalMelee::AdvanceLead(
    UnitState &u, const RegimentState &r, const Pose &lane,
    const std::optional<OpposingFront> &front, float dt, float looseness, float wing, bool closing_gap) const {
    u.melee_bypass_retry_tick = 0;
    u.melee_bypass_side = 0;
    if (HoldForWindup(u))
        return WindupTarget(u);
    const auto *in_lane = EnemyAhead(u, r, lane);
    const bool holding_line = r.ai_action == OrderType::HoldLine || r.ai_action == OrderType::Brace;
    if (!holding_line && front && (!in_lane || (wing != 0.f && looseness > 0.f)) &&
        AdvanceWing(u, r, lane, *front, dt, looseness, wing)) {
        FaceNearbyContact(u, r);
        return nullptr;
    }
    if (u.bypassing) {
        u.bypassing = false;
        u.contact_travel = {};
    }
    const auto *target = StrikeTarget(u, r.team);
    if (!target)
        target = in_lane;
    if (!target && !holding_line)
        target = EnemyAhead(u, r, lane, true);
    if (!target)
        return nullptr;

    const float desired = FightingDistance(u, *target);
    const auto offset = Ground(target->pose.position - u.pose.position);
    const float distance = Length(offset);
    const float range = MeleeReach(u, *target, u.archer ? DaggerWeapon(u).range : u.weapon.range);
    if (distance > desired && (distance > desired + .025f || distance > range)) {
        // Keep the advance on this stretch of the line. An open wing can extend past its old slot.
        const auto forward = Forward(lane.yaw);
        const auto right = Right(lane.yaw);
        const auto goal = target->pose.position - offset * (desired / distance);
        const float reach = holding_line ? r.formation.spacing_m * .25f :
            std::max(3.f * r.formation.spacing_m, closing_gap ? AssaultGapReach : 2.5f);
        // A fantasy bowman holding the line can step forward to counter an engaging spear.
        // Only the front file member takes this step. The regiment and its lane stay in place.
        const bool closes_on_spear = r.ai_action == OrderType::HoldLine && !r.braced && Engaged(r) &&
            u.d20 && u.archer && u.ranged_weapon == RangedWeapon::Bow && u.troop == UnitTroop::Infantry &&
            target->d20 && target->troop == UnitTroop::Spearman && distance <= target->weapon.range;
        const float forward_reach = closes_on_spear
            ? reach + std::clamp(target->weapon.range - range, 0.f, 1.65f * r.formation.spacing_m) : reach;
        // Keep the broader approach once that opponent enters weapon range.
        // Returning to the old lane at that point would reopen the same gap.
        const bool adjacent_lane = !holding_line &&
            std::abs(Dot(target->pose.position - lane.position, right)) >
                std::max(.55f, .75f * r.formation.spacing_m);
        const float file_looseness = holding_line ? 0.f : FileLooseness(u, r, looseness);
        const float half_lane = ((adjacent_lane ? 1.45f : .42f) +
                                 (holding_line ? .18f : .65f) * looseness + .5f * file_looseness) *
                                r.formation.spacing_m;
        const float depth = std::clamp(Dot(goal - lane.position, forward), -reach, forward_reach);
        const float lateral = std::clamp(Dot(goal - lane.position, right), -half_lane, half_lane);
        MoveTowards(u, lane.position + forward * depth + right * lateral, u.speed * dt,
                    adjacent_lane || file_looseness > 0.f ? dt : 0.f, !holding_line);
    }
    Face(u, target->pose.position);
    return target;
}

bool LocalMelee::AdvanceGap(UnitState &u, const UnitState &lead, const RegimentState &r,
                            float dt, float looseness) const {
    const auto forward = Forward(r.pose.yaw);
    const auto right = Right(r.pose.yaw);
    const float spacing = r.formation.spacing_m;
    const float clearance = std::max(.47f * spacing, BodyRadius(u) + BodyRadius(lead) + .055f);
    const auto offset = u.pose.position - lead.pose.position;
    const float across = Dot(offset, right);
    const bool committed = u.melee_bypass_side || (u.bypassing && std::abs(across) > .16f * spacing);
    const float side = committed ? (across < 0.f ? -1.f : 1.f)
                                 : ((u.id.value & 1u) ? -1.f : 1.f);
    const auto step_around = [&](float shoulder, bool &made_progress) {
        // Pass beside the shoulder first, then press forward through the opening.
        const float corner = std::clamp(across * shoulder / clearance, 0.f, 1.f);
        const float back = clearance + .25f * spacing;
        const bool changing_lanes = committed && across * shoulder < .15f * spacing;
        const bool needs_room = changing_lanes && Dot(offset, forward) > -back + .035f;
        const auto goal = needs_room ? lead.pose.position - forward * back + right * across
            : lead.pose.position + right * (clearance * shoulder) +
                forward * (changing_lanes ? -back : std::lerp(-.42f, .48f, corner) * spacing);
        const float leash = spacing * (1.6f + 1.45f * looseness);
        if (Distance(lead.slot.position, goal) > leash)
            return false;
        return MoveTowards(u, goal, u.speed * .78f * dt, dt, true, &made_progress);
    };
    return FollowSupportBypass(u, world_.tick, side, committed, step_around) || committed;
}

bool LocalMelee::AdvanceFlankSupport(UnitState &u, const RegimentState &r, const OpposingFront &front,
                                    float dt) const {
    const auto forward = Forward(r.pose.yaw);
    const auto right = Right(r.pose.yaw);
    const float spacing = r.formation.spacing_m;
    const auto from = u.pose.position;
    const float lateral = Dot(from, right);
    const float file = Dot(u.slot.position, right);
    const float offset = lateral - file;
    const float middle = (front.min_lateral + front.max_lateral) * .5f;
    const bool committed = u.melee_bypass_side || (u.bypassing && std::abs(offset) > .16f * spacing);
    const float preference = committed ? offset : file - middle;
    const float side = std::abs(preference) < .02f ? (u.id.value & 1u ? -1.f : 1.f)
                                                     : (preference < 0.f ? -1.f : 1.f);
    const float leash = std::clamp(spacing * 4.f, 3.2f, 6.f);
    const float stride = u.speed * .84f * dt;
    const auto go = [&](Vec3 goal, bool &made_progress) {
        const auto displacement = Ground(goal - u.slot.position);
        if (Dot(displacement, displacement) > leash * leash)
            return false;
        return MoveTowards(u, goal, stride, dt, true, &made_progress);
    };
    const auto around = [&](float shoulder, bool &made_progress) {
        const float enemy_edge = shoulder < 0.f ? front.min_lateral : front.max_lateral;
        const float clearance = BodyRadius(u) + front.body_radius + .18f;
        const float opening = std::clamp((enemy_edge - file) * shoulder + clearance,
                                         .72f * spacing, 2.5f * spacing);
        const float shift = opening - (lateral - file) * shoulder;
        const float depth = Dot(from, forward);
        const float room_forward = front.near_depth - depth;
        if (shift <= .18f * spacing) {
            // Once in the lane, follow it toward the contact instead of returning to the slot.
            const float distance = std::clamp(room_forward + .3f * spacing, .25f * spacing, spacing);
            return go(from + forward * distance, made_progress);
        }
        const auto side_step = right * (shoulder * std::min(shift, 1.15f * spacing));
        const auto heading = u.contact_travel;
        if (go(from + side_step + forward * std::clamp(room_forward, 0.f, .75f * spacing), made_progress))
            return true;
        // A body in the next rank can close the diagonal. Back out far enough
        // to clear that shoulder, then go forward on the same side.
        u.contact_travel = {};
        if (go(from + side_step - forward * (.34f * spacing), made_progress))
            return true;
        u.contact_travel = heading;
        return false;
    };
    return FollowSupportBypass(u, world_.tick, side, committed, around);
}

void LocalMelee::AdvanceSupport(UnitState &u, const UnitState &lead, const RegimentState &r,
                                float edge, float dt, float looseness, const OpposingFront *flank) const {
    if (HoldForWindup(u))
        return;
    const auto *target = StrikeTarget(u, r.team);
    if (target && world_.scenario.rules.regiment_tactics && IsSecondRankPike(u, r)) {
        Face(u, target->pose.position);
        return;
    }
    const bool room_to_press = !target ||
        Distance(u.pose.position, target->pose.position) > BodyRadius(u) + BodyRadius(*target) + .18f;
    if (!flank && looseness > 0.f && room_to_press && AdvanceGap(u, lead, r, dt, looseness)) {
        FaceNearbyContact(u, r);
        return;
    }
    if (target) {
        Face(u, target->pose.position);
        return;
    }
    const auto forward = Forward(r.pose.yaw);
    const float clearance = radii_[UnitIndex(u)] + radii_[UnitIndex(lead)];
    const float step = u.speed * dt;
    if (edge != 0.f && (u.bypassing || StrikeTarget(lead, r.team))) {
        const auto around_edge = [&](float shoulder, bool &made_progress) {
            const auto outside = Right(r.pose.yaw) * shoulder;
            const float side_gap = std::max(clearance + .18f, .70f * r.formation.spacing_m);
            const float lateral = Dot(u.pose.position - lead.pose.position, outside);
            const float ahead = Dot(lead.pose.position - u.pose.position, forward) + .20f;
            // Arc past the lead. When changing shoulders, leave space to cross behind it.
            const float advance = shoulder != edge && lateral < .15f * r.formation.spacing_m
                ? std::min(0.f, ahead - side_gap - .40f) : std::max(ahead, 0.f) * std::clamp(lateral / side_gap, 0.f, 1.f);
            const auto waypoint = u.pose.position + outside * (side_gap - lateral) + forward * advance;
            return Distance(u.slot.position, waypoint) <= std::max(2.5f * r.formation.spacing_m, 2.f) &&
                MoveTowards(u, waypoint, step, dt, true, &made_progress);
        };
        if (flank) {
            if (FollowSupportBypass(u, world_.tick, edge, u.bypassing, around_edge)) {
                FaceNearbyContact(u, r);
                return;
            }
        } else if (bool made_progress = false; around_edge(edge, made_progress)) {
            u.bypassing = true;
            FaceNearbyContact(u, r);
            return;
        }
    }
    const float gap = std::max(clearance + .10f, .70f * r.formation.spacing_m);
    Vec3 queue = lead.pose.position - forward * gap;
    if (lead.bypassing) {
        const auto right = Right(r.pose.yaw);
        queue = queue + right * Dot(u.slot.position - queue, right);
    }
    const float space_ahead = Dot(queue - u.pose.position, forward);
    const bool continuing_flank = flank && u.bypassing;
    if (!continuing_flank && space_ahead > .03f &&
        MoveTowards(u, queue, step, dt, space_ahead > .45f * r.formation.spacing_m)) {
        FaceNearbyContact(u, r);
        return;
    }
    // Sample idle files across ticks. Follow an existing lane on every tick.
    if (flank && (continuing_flank || ((world_.tick + u.id.value) % 4 == 0 && !StrikeTarget(lead, r.team))))
        AdvanceFlankSupport(u, r, *flank, dt);
    FaceNearbyContact(u, r);
}

void LocalMelee::AdvanceMounted(UnitState &u, const RegimentState &r, const MountedContact &contact, float dt) const {
    const auto *windup = WindupTarget(u);
    const auto *target = windup ? windup : StrikeTarget(u, r.team);
    const float spacing = r.formation.spacing_m;
    const float leash = std::clamp(5.f * spacing, 4.f, 8.f);
    // At blade range the horse slows to turn and strike.
    const float stride = std::min(u.speed * .35f, windup ? .8f : target ? 1.15f : 1.8f) * dt;
    const float yaw = u.pose.yaw;
    const float turn = 3.2f * dt * HorseCavalryTuning(u).turn_scale;
    const auto limit_facing = [&] {
        u.pose.yaw = yaw + std::clamp(std::remainder(u.pose.yaw - yaw, 2.f * Pi), -turn, turn);
    };
    const auto move = [&](Vec3 goal, float step, bool detour) {
        if (!MoveTowards(u, goal, step, detour ? dt : 0.f, detour))
            return false;
        limit_facing();
        return true;
    };
    if (!target) {
        // A settled shoulder is only a circulation waypoint. A live opponent just outside
        // weapon reach should draw the rider into contact even if its nominal rank did not move.
        const Pose approach_lane{u.pose.position, std::atan2(contact.forward.y, contact.forward.x)};
        if (const auto *nearby = EnemyAhead(u, r, approach_lane, true)) {
            const auto offset = Ground(nearby->pose.position - u.pose.position);
            const float distance = Length(offset);
            const float reach = MeleeReach(u, *nearby, u.archer ? DaggerWeapon(u).range : u.weapon.range);
            // A longer-armed enemy rider can halt the line before this rider's
            // weapon can reach. Close that part of the contact instead of circling.
            float contact_limit = reach + ContactSpacingMargin * spacing;
            if (const auto *enemy = Regiment(*nearby); enemy && IsHorseCavalry(*nearby)) {
                const float counter_range = nearby->archer ? DaggerWeapon(*nearby).range : nearby->weapon.range;
                contact_limit = std::max(contact_limit,
                    MeleeReach(*nearby, u, counter_range) + ContactSpacingMargin * enemy->formation.spacing_m);
            }
            if (distance > reach && distance <= std::min(contact_limit, 4.f)) {
                const auto goal = u.pose.position + offset * (1.f - FightingDistance(u, *nearby) / distance);
                if (Distance(goal, u.slot.position) <= leash) {
                    const auto heading = u.contact_travel;
                    if (move(goal, stride, true))
                        return;
                    u.contact_travel = heading;
                }
            }
        }
    }
    const float clearance = BodyRadius(u) + contact.body_radius + .24f;
    const float lane = Dot(u.slot.position - contact.centre, contact.right);
    const float nominal_lane = Dot(u.slot.position - r.pose.position, Right(r.pose.yaw));
    // Keep the side of the rider's own file as the enemy moves or changes facing.
    const float side = std::abs(nominal_lane) > .20f * spacing ? (nominal_lane < 0.f ? -1.f : 1.f)
                                                               : ((u.id.value & 1u) ? -1.f : 1.f);
    // Feed support files forward before swinging out past the leading riders.
    const float shift = IsFormationFrontRank(r, u) ? std::max(.85f * spacing, clearance) : .35f * spacing;
    const float shoulder = std::clamp(lane + side * shift, -contact.half_width - clearance,
                                      contact.half_width + clearance);
    auto goal = contact.centre + contact.right * shoulder -
                contact.forward * (contact.front_depth + clearance);
    const auto offset = Ground(goal - u.slot.position);
    const float distance = Length(offset);
    goal = u.slot.position + offset * (distance > leash ? leash / distance : 1.f);
    if (Distance(u.pose.position, goal) < .30f * spacing) {
        // Continue around the shoulder instead of settling at a fixed melee post.
        const auto tangent = contact.right * side;
        auto next = u.pose.position + tangent * (.8f * spacing) + contact.forward * (.65f * spacing);
        if (Distance(next, u.slot.position) <= leash && move(next, stride, true))
            return;
    }
    if (move(goal, stride, true))
        return;
    // If noses and flanks are blocked, open space behind the rider before circling.
    // The swept collision still applies to every candidate.
    const auto fallback = u.pose.position + contact.right * (side * .7f * spacing) -
        contact.forward * (1.1f * spacing);
    if (Distance(fallback, u.slot.position) <= leash && move(fallback, stride * .75f, false)) {
        u.contact_travel = Forward(u.pose.yaw);
        return;
    }
    if (target) {
        Face(u, target->pose.position);
        limit_facing();
    }
}

void LocalMelee::AdvanceEscort(UnitState &member, Pose station, float speed, float dt) const {
    if (Distance(member.pose.position, station.position) <= .05f) {
        member.pose.yaw = station.yaw;
        member.contact_travel = {};
        return;
    }
    MoveTowards(member, station.position, speed * dt, dt, true);
}

void LocalMelee::AdvanceLine(World &w, const RegimentState &r, float dt,
                             std::span<const RegimentEscort> escorts, bool closing_gap) const {
    if (HasOutwardRanks(r.formation.shape))
        return;
    const size_t columns = std::min<size_t>(r.formation.columns, r.slots.size());
    if (!HoldsContact(r) || columns == 0)
        return;
    const bool holding_line = r.ai_action == OrderType::HoldLine || r.ai_action == OrderType::Brace || r.braced;
    const auto *opponent = FindRegiment(w, opponents_[&r - w.regiments.data()]);
    const auto duration = ContactDuration(r, w.tick);
    constexpr Tick MountedReaction = 12;
    std::optional<MountedContact> mounted_contact;
    if (opponent && !holding_line && w.scenario.rules.sustained_melee && duration >= MountedReaction) {
        const auto offset = Ground(opponent->pose.position - r.pose.position);
        const auto footprint = Footprint(*opponent);
        const auto facing = Forward(opponent->pose.yaw);
        const auto broadside = Right(opponent->pose.yaw);
        // Circulate around the stretch of line actually hit. Aiming at
        // the centre of a long offset rank sends horses across its files.
        const auto local = offset - broadside * std::clamp(Dot(offset, broadside),
            -.5f * footprint.width_m, .5f * footprint.width_m);
        const float distance = Length(local);
        const auto axis = distance > .01f ? local * (1.f / distance) : Forward(r.pose.yaw);
        const Vec3 lateral{-axis.y, axis.x, 0.f};
        const auto half_extent = [&](Vec3 direction) {
            return .5f * (std::abs(Dot(direction, facing)) * footprint.depth_m +
                          std::abs(Dot(direction, broadside)) * footprint.width_m);
        };
        mounted_contact = MountedContact{opponent->pose.position, axis, lateral,
            half_extent(axis), half_extent(lateral), opponent->formation.body_radius_m};
    }
    const auto mounted = [&](UnitState &unit) {
        if (!mounted_contact || unit.troop != UnitTroop::Mounted || unit.platform != BattlePlatform::None ||
            duration < MountedReaction + ContactReactionDelay(unit.id))
            return false;
        AdvanceMounted(unit, r, *mounted_contact, dt);
        return true;
    };
    std::vector<UnitState *> by_slot(r.slots.size());
    for (auto id : r.units) {
        auto *unit = FindUnit(w, id);
        if (unit && unit->alive && !unit->skirmisher && !unit->skirmisher_returning &&
            unit->control != ControlMode::PlayerControlled && !FindRegimentEscort(escorts, id) &&
            !IsFortressAssaultTrooper(w, *unit) && !IsSiegeEquipmentCrew(w, id) &&
            unit->slot_index < by_slot.size())
            by_slot[unit->slot_index] = unit;
    }
    if (r.formation.shape == FormationShape::Wedge) {
        // Interior riders have two files immediately ahead of them. Follow the
        // one with the clearer track, or take its place if both posts are empty.
        for (size_t row = 1, first = 0; first < by_slot.size(); first += row++) {
            const auto width = std::min(row, by_slot.size() - first);
            for (size_t file = 0; file < width; ++file) {
                auto *unit = by_slot[first + file];
                if (!unit)
                    continue;
                if (mounted(*unit))
                    continue;
                const float looseness = ContactLooseness(duration, ContactReactionDelay(unit->id));
                if (file == 0 || file + 1 == width) {
                    AdvanceLead(*unit, r, unit->slot, std::nullopt, dt, looseness, 0.f, closing_gap);
                } else if (!holding_line && (closing_gap || duration >= MountedReaction)) {
                    const auto previous = first - (row - 1);
                    const auto *left = by_slot[previous + file - 1];
                    const auto *right = by_slot[previous + file];
                    const auto *lead = left && right
                        ? (Distance(left->pose.position, unit->pose.position) < Distance(right->pose.position, unit->pose.position)
                            ? left : right)
                        : left ? left : right;
                    if (lead)
                        AdvanceSupport(*unit, *lead, r, 0.f, dt, looseness);
                    else
                        AdvanceLead(*unit, r, unit->slot, std::nullopt, dt, looseness, 0.f, closing_gap);
                }
            }
        }
        return;
    }
    const auto opposing_front = FindOpposingFront(r, columns);
    const bool drives = w.scenario.rules.regiment_tactics && IsAttacking(r.ai_action) &&
                        !r.disordered && !r.braced && r.cavalry_phase == CavalryPhase::None;
    const auto forward = Forward(r.pose.yaw);
    const auto right = Right(r.pose.yaw);
    const float spacing = r.formation.spacing_m;
    Vec3 threatened_side{};
    float threatened_edge = 0.f;
    if (opponent && !holding_line && r.formation.shape == FormationShape::Rectangle) {
        const auto offset = Ground(opponent->pose.position - r.pose.position);
        const auto footprint = Footprint(r);
        const float depth = Dot(offset, forward);
        const float across = Dot(offset, right);
        const float half_depth = footprint.depth_m * .5f;
        const float half_width = footprint.width_m * .5f;
        if (depth < -half_depth && std::abs(across) <= half_width + spacing) {
            threatened_side = forward * -1.f;
            threatened_edge = half_depth;
        } else if (std::abs(across) > half_width && std::abs(depth) <= half_depth &&
                   Dot(Forward(opponent->pose.yaw), forward) > -.75f) {
            threatened_side = right * (across < 0.f ? -1.f : 1.f);
            threatened_edge = half_width;
        }
    }
    const auto answer_threat = [&](UnitState &unit) {
        // The wider contact radius can freeze the line before blades meet.
        // Give the nearby files a short response outside the threatened edge.
        if (threatened_side == Vec3{} || unit.troop == UnitTroop::Mounted ||
            unit.platform != BattlePlatform::None ||
            threatened_edge - Dot(unit.slot.position - r.pose.position, threatened_side) > 1.40f * spacing)
            return false;
        if (HoldForWindup(unit))
            return true;
        if (const auto *target = StrikeTarget(unit, r.team)) {
            if (target->regiment != opponent->id)
                return false;
            Face(unit, target->pose.position);
            return true;
        }
        const float range = unit.archer ? DaggerWeapon(unit).range : unit.weapon.range;
        float best = std::min(range + 1.05f * spacing, 4.f);
        const UnitState *target = nullptr;
        Neighbors(unit.pose.position, best, r.team);
        for (const auto index : nearby_) {
            const auto &candidate = world_.units[index];
            if (candidate.regiment != opponent->id || candidate.skirmisher || candidate.skirmisher_returning ||
                Dot(candidate.pose.position - r.pose.position, threatened_side) <= threatened_edge)
                continue;
            const auto offset = Ground(start_[index] - unit.pose.position);
            const float distance = Length(offset);
            if (distance >= best || Dot(offset, threatened_side) <= 0.f ||
                UnitTerrainLimit(world_, unit.pose.position, start_[index], .002f) < 1.f)
                continue;
            best = distance;
            target = &candidate;
        }
        if (!target)
            return false;

        const auto offset = Ground(target->pose.position - unit.pose.position);
        const float distance = Length(offset);
        const float desired = FightingDistance(unit, *target);
        if (distance > desired) {
            const auto goal = unit.pose.position + offset * (1.f - desired / distance);
            const auto shift = Ground(goal - unit.slot.position);
            const float length = Length(shift);
            const float leash = 1.15f * spacing;
            MoveTowards(unit, unit.slot.position + shift * (length > leash ? leash / length : 1.f),
                        unit.speed * dt, dt, true);
        }
        Face(unit, target->pose.position);
        return true;
    };
    for (size_t column = 0; column < columns; ++column) {
        UnitState *ahead = nullptr;
        const UnitState *pressure_target = nullptr;
        for (size_t index = column; index < by_slot.size(); index += r.formation.columns) {
            auto *unit = by_slot[index];
            if (!unit)
                continue;
            if (IsSiegeEngine(unit->platform) || mounted(*unit))
                continue;
            if (answer_threat(*unit)) {
                pressure_target = nullptr;
                ahead = unit;
                continue;
            }
            const Tick delay = ContactReactionDelay(unit->id);
            const float looseness = r.formation.shape == FormationShape::Rectangle
                ? ContactLooseness(duration, delay) : 0.f;
            if (!ahead) {
                const float wing = columns <= 1 || looseness == 0.f ? 0.f
                    : column == 0 ? -1.f : column + 1 == columns ? 1.f : 0.f;
                const auto *target = AdvanceLead(*unit, r, r.slots[column], opposing_front, dt, looseness, wing, closing_gap);
                if (drives)
                    pressure_target = target;
            } else {
                const bool first_support = index - r.formation.columns == ahead->slot_index &&
                                           ahead->slot_index < r.formation.columns;
                float edge = 0.f;
                if (first_support && (!w.scenario.rules.sustained_melee || duration >= delay) &&
                    r.ai_action != OrderType::HoldLine &&
                    r.ai_action != OrderType::Brace)
                    edge = columns == 1 ? (unit->id.value % 2 ? -1.f : 1.f)
                                       : column == 0 ? -1.f : column + 1 == columns ? 1.f : 0.f;
                float press = 0.f;
                const float file_looseness = FileLooseness(*unit, r, looseness);
                const bool ranks_have_opened = looseness >= .75f && ahead->bypassing;
                if (edge == 0.f && !holding_line && file_looseness > .15f && opposing_front &&
                    (first_support || ranks_have_opened)) {
                    const float depth = Dot(ahead->pose.position, forward);
                    const float lateral = Dot(ahead->pose.position, right);
                    const float margin = r.formation.spacing_m;
                    if (depth >= opposing_front->near_depth - 2.f * margin &&
                        depth <= opposing_front->far_depth + margin &&
                        lateral >= opposing_front->min_lateral - margin &&
                        lateral <= opposing_front->max_lateral + margin)
                        press = file_looseness;
                }
                const auto *flank = (!first_support || edge != 0.f) && !holding_line &&
                    file_looseness > .15f && opposing_front
                    ? &*opposing_front : nullptr;
                AdvanceSupport(*unit, *ahead, r, edge, dt, press, flank);
                if (pressure_target) {
                    QueueRankShove(*ahead, *unit, *pressure_target, r, forward, dt);
                    pressure_target = nullptr;
                }
            }
            ahead = unit;
        }
    }
}

void LocalMelee::QueueRankShove(const UnitState &lead, const UnitState &support,
                                   const UnitState &target, const RegimentState &regiment,
                                   Vec3 forward, float dt) const {
    const auto *defending = Regiment(target);
    if (!defending || defending->team == regiment.team || IsSiegeEngine(target.platform) ||
        (regiment.ai_target && regiment.ai_target != target.regiment) ||
        lead.bypassing || support.bypassing)
        return;
    const auto behind = Ground(lead.pose.position - support.pose.position);
    const float depth = Dot(behind, forward);
    const float spacing = regiment.formation.spacing_m;
    if (depth < .35f * spacing || depth > 1.18f * spacing ||
        std::abs(Dot(behind, {-forward.y, forward.x, 0.f})) > .45f * spacing)
        return;
    const auto offset = Ground(target.pose.position - lead.pose.position);
    const float range = Length(offset);
    const float reach = std::max(BodyRadius(lead) + BodyRadius(target) + .20f,
                                 .75f * (lead.archer ? DaggerWeapon(lead).range : lead.weapon.range));
    if (range < .01f || range > reach || Dot(offset, forward) < range * .6f ||
        (defending->braced && Dot(offset, Forward(defending->pose.yaw)) < -range * .6f))
        return;
    const float resistance = target.troop == UnitTroop::Mounted || IsElephant(target.platform)
                                ? .45f : 1.f;
    shoves_.push_back({UnitIndex(lead), UnitIndex(target),
                      .85f * dt * regiment.cohesion * resistance, false});
}

void LocalMelee::QueueCavalryShove(const UnitState &source, const UnitState &target,
                                   float damage, AttackAspect aspect) const {
    if (damage <= 0.f || Team(source) == Team(target) || IsSiegeEngine(target.platform))
        return;
    const auto *defending = Regiment(target);
    const auto &initial = world_.scenario.units[UnitIndex(target)];
    const float weight = std::min(1.f, damage / initial.health);
    const float shove = HorseCavalryTuning(source).shove_scale;
    const bool elephant = IsElephant(source.platform);
    const bool resisted = defending && (defending->formation.shape == FormationShape::Square &&
        (IsHorseCavalry(source) || elephant) ? SquareResistsCavalry(*defending, source, target)
                                           : defending->braced && aspect == AttackAspect::Front);
    const float brace = resisted ? .20f : 1.f;
    const float distance = elephant ? (.85f + 1.4f * weight) * brace
                                   : std::min(.55f, (.18f + weight * .55f) * shove * brace);
    shoves_.push_back({UnitIndex(source), UnitIndex(target),
                      distance, true, elephant && !resisted});
}

LocalMelee::ShoveClearance LocalMelee::SweepShove(const UnitState &unit, Vec3 direction,
                                                 float distance) const {
    const auto from = unit.pose.position;
    const float radius = BodyRadius(unit);
    const float terrain = UnitTerrainLimit(world_, from, from + direction * distance, radius);
    ShoveClearance result{distance * terrain, {}};
    if (world_.scenario.fortress && !FortressMeleePath(world_, from, from + direction * result.distance))
        return {0.f, {}};
    if (result.distance < .0001f)
        return result;
    // The same broad phase encloses ordinary movement and the shoves accepted so
    // far. Test the current body locations: the earlier accepted motion is complete.
    Neighbors(from, result.distance + radius + max_radius_ + .1f);
    for (const auto candidate : nearby_) {
        const auto &other = world_.units[candidate];
        if (!other.alive || other.id == unit.id || std::abs(from.z - other.pose.position.z) > 1.8f)
            continue;
        const auto gap = Ground(from - other.pose.position);
        const double approach = -double(Dot(gap, direction));
        if (approach <= 0.0)
            continue;
        const double combined = double(radius) + radii_[candidate];
        const double separation = double(gap.x) * gap.x + double(gap.y) * gap.y;
        const double c = std::max(0.0, separation - combined * combined);
        const double discriminant = approach * approach - c;
        if (discriminant < 0.0)
            continue;
        const float first = std::max(0.f, float(approach - std::sqrt(discriminant)) - .0001f);
        if (first < result.distance) {
            result.distance = first;
            result.blocker = candidate;
        }
    }
    return result;
}

namespace {
bool CanBeDisplacedByElephant(const World &world, const UnitState &unit) {
    return unit.platform == BattlePlatform::None && unit.troop != UnitTroop::Mounted &&
        !unit.dragon_body_wound_limit && CavalryImpactGrounded(world, unit, unit) &&
        !IsTimeSuspended(world, unit.regiment, unit.id);
}
} // namespace

void LocalMelee::ShoveUnit(World &world, size_t index, Vec3 direction, float distance, float budget,
                           unsigned transfers, bool elephant_impact) const {
    auto &unit = world.units[index];
    distance = std::min(distance, budget - shoved_[index]);
    const auto *regiment = Regiment(unit);
    if (!unit.alive || distance < .0001f || IsSiegeEngine(unit.platform) ||
        (regiment && regiment->wall_detachment) ||
        (elephant_impact && !CanBeDisplacedByElephant(world, unit)))
        return;
    if (elephant_impact && regiment && regiment->braced && IsAtFormationPost(*regiment, unit) &&
        Dot(direction, Forward(regiment->formation.shape == FormationShape::Square
                                  ? unit.slot.yaw : regiment->pose.yaw)) < -.5f)
        return;
    auto clearance = SweepShove(unit, direction, distance);
    if (transfers && clearance.blocker && clearance.distance < distance * .75f) {
        const auto follower = *clearance.blocker;
        if (Team(world.units[follower]) == Team(unit)) {
            const float transfer = elephant_impact ? .92f : .75f;
            ShoveUnit(world, follower, direction, (distance - clearance.distance) * transfer,
                      budget, transfers - 1, elephant_impact);
            clearance = SweepShove(unit, direction, distance);
        }
    }
    if (auto *observer = command::CurrentExecutionObserver())
        observer->UnitLimit(unit.regiment, unit.id, clearance.distance,
                            clearance.blocker ? world.units[*clearance.blocker].id : UnitId{});
    if (clearance.distance < .0001f)
        return;
    unit.pose.position = unit.pose.position + direction * clearance.distance;
    shoved_[index] += clearance.distance;
    shove_margin_ = std::max(shove_margin_, shoved_[index]);
}

void LocalMelee::ApplyShoves(World &world) const {
    if (shoves_.empty())
        return;
    if (shoved_.empty())
        shoved_.resize(world.units.size());
    for (const auto &shove : shoves_) {
        auto &source = world.units[shove.source];
        const auto &target = world.units[shove.target];
        if (!target.alive && !shove.breakthrough)
            continue;
        // A charge was confirmed before simultaneous casualties were applied.
        // Ongoing rank pressure still needs a living fighter and a clear lane.
        if (!shove.impact && (!source.alive ||
            (!world.scenario.obstacles.empty() &&
             UnitTerrainLimit(world, source.pose.position, target.pose.position, .002f) < 1.f)))
            continue;
        const auto offset = Ground(target.pose.position - source.pose.position);
        const float separation = Length(offset);
        if (separation < .001f)
            continue;
        const auto direction = offset * (1.f / separation);
        if (!shove.breakthrough) {
            ShoveUnit(world, shove.target, direction, shove.distance, shove.impact ? .55f : .045f, 1);
            continue;
        }

        constexpr unsigned MaxRankTransfers = 5;
        constexpr float FootImpactBudget = 1.7f;
        constexpr float ElephantAdvanceBudget = 1.f;
        ShoveUnit(world, shove.target, direction, shove.distance, FootImpactBudget, MaxRankTransfers, true);
        if (!source.alive || (Regiment(source) && Regiment(source)->wall_detachment))
            continue;
        const float advance = std::min(shove.distance * .75f, ElephantAdvanceBudget - shoved_[shove.source]);
        if (advance < .0001f)
            continue;
        auto clearance = SweepShove(source, direction, advance);
        // A body checked by the wider shoulder can be in a neighboring file.
        // Give that file the remaining impulse, then sweep the animal again.
        if (clearance.blocker && *clearance.blocker != shove.target &&
            Team(world.units[*clearance.blocker]) != Team(source)) {
            ShoveUnit(world, *clearance.blocker, direction, (advance - clearance.distance) * .8f,
                      FootImpactBudget, MaxRankTransfers, true);
            clearance = SweepShove(source, direction, advance);
        }
        source.pose.position = source.pose.position + direction * clearance.distance;
        shoved_[shove.source] += clearance.distance;
        shove_margin_ = std::max(shove_margin_, shoved_[shove.source]);
    }
    shoves_.clear();
}

Vec3 LocalMelee::ScreenWaypoint(const UnitState &u, Vec3 goal, Vec3 fallback) const {
    const auto start = u.pose.position;
    const float radius = radii_[UnitIndex(u)];
    const auto clear = [&](Vec3 a, Vec3 b) { return UnitTerrainLimit(world_, a, b, radius) >= 1.f; };
    if (!clear(goal, goal))
        goal = fallback;
    if (clear(start, goal))
        return goal;
    // If a flank station is separated by water, follow the shortest visible first
    // leg around the blocking rectangle. Re-evaluate from the next position.
    Vec3 next = start;
    float best = std::numeric_limits<float>::infinity();
    const float margin = radius + .35f;
    for (const auto &box : world_.scenario.obstacles) {
        if (!TerrainBlocksMovement(box))
            continue;
        const Pose obstacle{{(box.min_x + box.max_x) * .5f, (box.min_y + box.max_y) * .5f, start.z}, 0};
        if (SweepLimit({start, 0}, {goal, 0}, {2.f * radius, 2.f * radius}, obstacle,
                       {box.max_y - box.min_y, box.max_x - box.min_x}) >= 1.f)
            continue;
        for (float x : {box.min_x - margin, box.max_x + margin})
            for (float y : {box.min_y - margin, box.max_y + margin}) {
                const Vec3 corner{x, y, start.z};
                const float travel = Distance(start, corner);
                const float cost = travel + Distance(corner, goal);
                if (travel > .25f && cost < best && clear(start, corner)) {
                    next = corner;
                    best = cost;
                }
            }
    }
    return next;
}

bool LocalMelee::UseScreenCover(UnitState &unit, const RegimentState &regiment, Vec3 station, float dt) const {
    const auto &props = world_.scenario.skirmisher_cover;
    if (props.empty() || unit.ranged_weapon != RangedWeapon::Musket ||
        (unit.ammunition && !unit.ammunition_remaining) || regiment.waypoint < regiment.route.size() ||
        regiment.following_officer)
        return false;
    const RegimentState *threat = nullptr;
    float closest = MaxProjectileRange(world_, unit);
    for (const auto &other : world_.regiments) {
        const float gap = ProjectileDistance(unit.pose.position, other.pose.position);
        if (other.team == regiment.team || gap > closest || other.panic ||
            gap > ProjectileRange(world_, unit, other.pose.position) ||
            !std::ranges::any_of(other.units, [&](UnitId id) { return FindUnit(world_, id)->alive; }))
            continue;
        if (EvaluateTerrainShot(unit.pose.position, other.pose.position, world_.scenario.obstacles).blocked)
            continue;
        threat = &other;
        closest = gap;
    }
    if (!threat)
        return false;
    size_t chosen = props.size();
    float best = 36.f; // Search only the neighbourhood of this figure's screen station.
    Vec3 goal{};
    const auto wing = Right(regiment.pose.yaw);
    const float side = Dot(station - regiment.pose.position, wing) < 0.f ? -1.f : 1.f;
    for (size_t i = 0; i < props.size(); ++i) {
        const auto offset = Ground(props[i].center - station);
        const float score = Dot(offset, offset);
        const Vec3 from_unit = Ground(props[i].center - unit.pose.position);
        if (score >= best || Dot(from_unit, from_unit) > 36.f ||
            std::ranges::find(claimed_screen_cover_, i) != claimed_screen_cover_.end())
            continue;
        const Vec3 away = Ground(props[i].center - threat->pose.position);
        const float length = Length(away);
        if (length < .01f)
            continue;
        Vec3 post = props[i].center + away * ((props[i].radius + .32f) / length);
        post.z = unit.pose.position.z;
        if (Dot(post - regiment.pose.position, wing) * side < Footprint(regiment).width_m * .5f + .3f ||
            UnitTerrainLimit(world_, unit.pose.position, post, radii_[UnitIndex(unit)]) < 1.f)
            continue;
        if (const auto &bounds = world_.scenario.field_bounds;
            bounds && (std::abs(post.x) > bounds->half_width_m || std::abs(post.y) > bounds->half_height_m))
            continue;
        Neighbors(post, .55f);
        const bool occupied = std::ranges::any_of(nearby_, [&](size_t index) {
            const auto &other = world_.units[index];
            return other.id != unit.id && other.alive && Length(Ground(other.pose.position - post)) < .55f;
        });
        if (occupied)
            continue;
        chosen = i;
        best = score;
        goal = post;
    }
    if (chosen == props.size())
        return false;
    claimed_screen_cover_.push_back(chosen);
    if (Length(Ground(unit.pose.position - goal)) < .08f)
        Face(unit, threat->pose.position);
    else
        MoveTowards(unit, goal, unit.speed * dt, dt, true);
    return true;
}

void LocalMelee::AdvanceSkirmisher(UnitState &u, const RegimentState &r, float dt) const {
    if (HoldForWindup(u))
        return;
    if (u.skirmisher && DaggerDrawn(u)) {
        if (const auto *target = StrikeTarget(u, r.team)) {
            Face(u, target->pose.position);
            return;
        }
        const UnitState *nearest = nullptr;
        float best = 2.f;
        Neighbors(u.pose.position, best, r.team);
        for (auto index : nearby_) {
            const auto &other = world_.units[index];
            const float distance = Distance(u.pose.position, other.pose.position);
            if (distance < best &&
                UnitTerrainLimit(world_, u.pose.position, other.pose.position, .002f) >= 1.f) {
                nearest = &other;
                best = distance;
            }
        }
        if (nearest) {
            const auto goal = nearest->pose.position - (nearest->pose.position - u.pose.position) *
                                                        (FightingDistance(u, *nearest) / best);
            MoveTowards(u, goal, u.speed * dt, dt);
        }
        return;
    }
    const auto forward = Forward(r.pose.yaw);
    const auto right = Right(r.pose.yaw);
    const auto relative = u.pose.position - r.pose.position;
    const auto footprint = Footprint(r);
    const auto column = u.slot_index % r.formation.columns;
    const float side = (float(column) - float(r.formation.columns - 1) * .5f) * r.formation.spacing_m;
    const float sign = side == 0.f ? (u.id.value % 2 ? -1.f : 1.f) : std::copysign(1.f, side);
    const float flank = footprint.width_m * .5f + 1.45f + std::abs(side) * .35f;
    const float tail = -footprint.depth_m * .5f - .7f;
    const auto trail = r.pose.position + forward * tail;
    const float desired_depth = footprint.depth_m * .5f + 2.f - std::abs(side) * .42f;
    const float lateral = Dot(relative, right) * sign;
    const float depth = Dot(relative, forward);
    if (u.skirmisher_returning) {
        if (Distance(u.pose.position, u.slot.position) < .06f) {
            u.skirmisher_returning = false;
            u.contact_travel = {};
            return;
        }
        auto goal = u.slot.position;
        const float slot_depth = Dot(u.slot.position - r.pose.position, forward);
        if (lateral > footprint.width_m * .5f && depth > slot_depth + .2f)
            goal = u.pose.position + forward * (tail - depth);
        const bool returning_from_scenery = u.ranged_weapon == RangedWeapon::Musket &&
                                            !world_.scenario.skirmisher_cover.empty();
        if (returning_from_scenery && !ClearMove(u, u.slot.position)) {
            // Enter the slot from its nearest end of the formation when a neighbour blocks the direct path.
            const float edge = (slot_depth < 0.f ? -1.f : 1.f) * (footprint.depth_m * .5f + 1.f);
            const float file = Dot(u.slot.position - r.pose.position, right);
            if (lateral > footprint.width_m * .5f && std::abs(depth - edge) > .20f)
                goal = u.pose.position + forward * (edge - depth);
            else
                goal = r.pose.position + forward * edge + right * file;
        } else if (returning_from_scenery) {
            goal = u.slot.position;
        }
        MoveTowards(u, ScreenWaypoint(u, goal, trail), u.speed * dt, dt, returning_from_scenery);
        return;
    }
    const auto wing = r.pose.position + right * (flank * sign);
    const auto station = wing + forward * desired_depth;
    const float radius = radii_[UnitIndex(u)];
    const bool withdrawing = IsWithdrawing(r.ai_action) || r.retreat_waypoint.has_value();
    const bool station_clear = UnitTerrainLimit(world_, u.pose.position, station, radius) >= 1.f;
    // Run on a clear approach to get past the moving line. Tight terrain detours use a walk.
    const bool howl = MagicModifiers(world_, r.id, u.id).suppress_melee_gain;
    const float screen_step = u.speed * dt * (!withdrawing && station_clear && !howl ? 1.45f : 1.f);
    if (depth < tail - .5f && (withdrawing || !station_clear)) {
        MoveTowards(u, ScreenWaypoint(u, trail, r.pose.position), screen_step, dt);
        return;
    }
    if (lateral > footprint.width_m * .5f + .2f && UseScreenCover(u, r, station, dt))
        return;
    if (lateral < flank - .3f) {
        // Use an open side exit when there is room, otherwise step around the last row.
        const auto side_exit = wing + forward * depth;
        if (UnitTerrainLimit(world_, u.pose.position, side_exit, radius) >= 1.f &&
            ClearMove(u, side_exit)) {
            MoveTowards(u, side_exit, screen_step, dt);
            return;
        }
        const auto rear_exit = lateral < footprint.width_m * .5f && depth > tail + .2f
                                   ? u.pose.position + forward * (tail - depth)
                                   : wing + forward * std::min(depth, tail);
        MoveTowards(u, ScreenWaypoint(u, rear_exit, trail), screen_step, dt);
        return;
    }
    // Once clear of the ranks, move to a firing station in front of the shoulder.
    const auto shoulder = wing + forward * std::clamp(depth, tail, footprint.depth_m * .5f);
    const auto fallback = UnitTerrainLimit(world_, shoulder, shoulder, radius) >= 1.f ? shoulder : trail;
    MoveTowards(u, ScreenWaypoint(u, station, fallback), screen_step, dt);
}
} // namespace battle
