#include "Fortress.h"
#include "LocalMelee.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"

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

bool InFortressCourtyard(const MarchFortress &fort, Vec3 point) {
    const auto local = point - fort.center;
    return std::abs(local.x) < fort.half_width - .2f && std::abs(local.y) < fort.half_height - .2f;
}

std::optional<int32_t> LivingCourtyardArmyCommand(const World &world) {
    const auto &fort = world.scenario.fortress;
    if (!fort || world.siege_segments.empty())
        return {};
    for (const auto &officer : world.officers) {
        const auto *unit = FindUnit(world, officer.unit);
        if (!unit || !unit->alive || unit->regiment || unit->independent_team != fort->defending_team ||
            std::abs(unit->pose.position.z - fort->center.z) > .18f ||
            !InFortressCourtyard(*fort, unit->pose.position))
            continue;
        const bool general = world.command_state
            ? std::ranges::any_of(world.command_state->hierarchy.nodes, [&](const auto &node) {
                return node.level == command::Level::Army && node.commander == officer.id;
            })
            : officer.role == 1;
        if (general)
            return fort->defending_team;
    }
    return {};
}

bool UsesCourtyardAssault(const World &world, const RegimentState &regiment) {
    return IsSiegeAttacker(world, regiment.team) && !regiment.panic && !regiment.units.empty() &&
        !regiment.following_officer && !regiment.wall_detachment && !regiment.fortress_transit &&
        regiment.order && regiment.order->status == OrderStatus::Active &&
        regiment.order->priority == SiegeAssaultPriority && !regiment.order->player_direct &&
        regiment.order->type == OrderType::HoldLine &&
        (!regiment.order->expiry_tick || world.tick < regiment.order->expiry_tick) &&
        InFortressCourtyard(*world.scenario.fortress, regiment.pose.position);
}

bool IsInwardAssaultTransit(const World &world, const RegimentState &regiment) {
    return regiment.fortress_transit && regiment.order && IsSiegeAttacker(world, regiment.team) &&
        regiment.order->priority == SiegeAssaultPriority && !regiment.order->player_direct &&
        InFortressCourtyard(*world.scenario.fortress, regiment.fortress_transit->destination.position) &&
        !InFortressCourtyard(*world.scenario.fortress, regiment.pose.position);
}

const UnitState *CourtyardAttackTarget(const World &world, const RegimentState &regiment) {
    const auto &order = regiment.order;
    if (!IsSiegeAttacker(world, regiment.team) || regiment.panic || regiment.wall_detachment ||
        regiment.following_officer || !order || order->status != OrderStatus::Active ||
        !IsAttacking(order->type) || !order->target_unit ||
        (order->expiry_tick && world.tick >= order->expiry_tick))
        return nullptr;
    const auto *target = FindUnit(world, order->target_unit);
    const auto &fort = *world.scenario.fortress;
    if (!target || !target->alive || target->regiment || UnitTeam(world, *target) == regiment.team ||
        std::abs(target->pose.position.z - fort.center.z) > .18f ||
        !InFortressCourtyard(fort, target->pose.position))
        return nullptr;
    const bool within_reach = InFortressCourtyard(fort, regiment.pose.position) ||
        std::ranges::any_of(regiment.units, [&](UnitId id) {
            const auto &unit = *FindUnit(world, id);
            return InFortressCourtyard(fort, unit.pose.position) &&
                unit.pose.position.z == fort.center.z &&
                UnitTerrainLimit(world, unit.pose.position, target->pose.position, .002f) >= 1.f;
        });
    return within_reach ? target : nullptr;
}

std::array<std::pair<Vec3, Vec3>, 10> FortressRoofLadders(const MarchFortress &fort) {
    std::array<std::pair<Vec3, Vec3>, 10> ladders;
    size_t index = 0;
    const Vec3 walk{0.f, 0.f, fort.walk_height};
    const Vec3 roof{0.f, 0.f, MarchFortressTowerWalkHeight(fort)};
    const float half = MarchFortressTowerHalfWidth(fort);
    for (const auto corner : MarchFortressTowers(fort)) {
        for (const auto inward : {Vec3{corner.x < fort.center.x ? 1.f : -1.f, 0.f, 0.f},
                                  Vec3{0.f, corner.y < fort.center.y ? 1.f : -1.f, 0.f}})
            ladders[index++] = {corner + inward * (half + .02f) + walk,
                                corner + inward * (.45f * half) + roof};
    }
    const auto gate = MarchFortressGatehouse(fort);
    for (const float side : {-1.f, 1.f}) {
        const Vec3 edge{fort.center.x - fort.half_width, side < 0.f ? gate.min_y : gate.max_y, fort.center.z};
        ladders[index++] = {edge + Vec3{0.f, side * .02f, walk.z},
                            edge + Vec3{0.f, -side * .30f * half, MarchFortressGateWalkHeight(fort)}};
    }
    return ladders;
}

namespace {
constexpr float NoRoute = std::numeric_limits<float>::max();
constexpr float EndpointTolerance = .002f;

struct DeckLink {
    Vec3 lower, upper;
    bool connected{};
};

struct DeckDestination {
    Vec3 point{};
    float distance{NoRoute};
    bool climbing{};
};

class DeckRoutes {
public:
    explicit DeckRoutes(const World &world) : world_(world), fort_(*world.scenario.fortress) {
        const auto append = [&](Vec3 lower, Vec3 upper) {
            if (Distance(lower, upper) < EndpointTolerance)
                return;
            const bool connected = FortressDeckMeleePath(world_, upper, upper) &&
                (lower.z == fort_.center.z || FortressDeckMeleePath(world_, lower, lower));
            links_.push_back({lower, upper, connected});
            ends_.push_back(lower);
            ends_.push_back(upper);
        };
        for (size_t i = 0; i < fort_.ladder_feet.size(); ++i)
            append(fort_.ladder_feet[i], fort_.ladder_tops[i]);
        for (const auto &[lower, upper] : FortressRoofLadders(fort_))
            append(lower, upper);

        for (const auto &unit : world.units) {
            if (!unit.alive || UnitTeam(world, unit) != fort_.defending_team)
                continue;
            const auto position = unit.pose.position;
            if (std::abs(position.z - fort_.center.z) <= .18f && InFortressCourtyard(fort_, position))
                courtyard_.push_back(&unit);
            else if (position.z > fort_.center.z && FortressDeckMeleePath(world_, position, position))
                garrison_.push_back(&unit);
        }
        const auto count = ends_.size();
        edges_.resize(count, std::vector<float>(count, NoRoute));
        for (size_t a = 0; a < count; ++a) {
            if (links_[a / 2].connected)
                edges_[a][a ^ 1] = Distance(ends_[a], ends_[a ^ 1]);
            for (size_t b = a + 1; b < count; ++b) {
                if (b == (a ^ 1) || !SameDeck(ends_[a], ends_[b]))
                    continue;
                edges_[a][b] = edges_[b][a] = Distance(ends_[a], ends_[b]);
            }
        }
        advance_ = RouteToDeck();
        descend_ = RouteToDeck(true);
    }

    bool HasCourtyardEnemy() const { return !courtyard_.empty(); }
    bool HasDeckEnemy() const { return !garrison_.empty(); }

    DeckDestination ClearLadderFoot(Vec3 from, float radius, unsigned file) const {
        const float clearance = 3.f * radius + .15f;
        const auto foot = std::ranges::min_element(fort_.ladder_feet, {}, [&](Vec3 point) {
            return Distance(from, point);
        });
        if (Distance(from, *foot) >= clearance)
            return {};
        const auto inward = fort_.center - *foot;
        const auto forward = inward * (1.f / std::max(.01f, Length(inward)));
        const Vec3 lateral{-forward.y, forward.x, 0.f};
        const auto goal = *foot + (forward + lateral * (file % 2 ? 1.f : -1.f)) * (clearance + .2f);
        return {goal, Distance(from, goal), false};
    }

    const UnitState *GroundEnemy(Vec3 from, float radius) const {
        const UnitState *best = nullptr;
        float distance = NoRoute;
        for (const auto *enemy : courtyard_) {
            const auto point = enemy->pose.position;
            const auto gap = Distance(from, point);
            if (gap < distance && UnitTerrainLimit(world_, from, point, radius) >= 1.f) {
                best = enemy;
                distance = gap;
            }
        }
        return best;
    }

    DeckDestination Choose(Vec3 from, float radius, bool descend) const {
        const auto &route = descend ? descend_ : advance_;
        DeckDestination best;
        const bool on_ground = OnGround(from);
        for (size_t i = 0; i < links_.size(); ++i) {
            const auto &link = links_[i];
            // A save can occur between rungs. Continue along the same physical ladder.
            if (from.z <= link.lower.z || from.z >= link.upper.z)
                continue;
            const auto fraction = (from.z - link.lower.z) / (link.upper.z - link.lower.z);
            if (Distance(from, link.lower + (link.upper - link.lower) * fraction) > EndpointTolerance)
                continue;
            const auto landing = descend || !link.connected ? link.lower : link.upper;
            return {landing, Distance(from, landing), true};
        }
        if (!descend && !on_ground) {
            for (const auto *unit : garrison_) {
                const auto point = unit->pose.position;
                const float distance = Distance(from, point);
                if (distance < best.distance && SameDeck(from, point))
                    best = {point, distance, false};
            }
        }
        for (size_t i = 0; i < ends_.size(); ++i) {
            if (route[i].distance == NoRoute || on_ground != OnGround(ends_[i]))
                continue;
            const auto distance = Distance(from, ends_[i]);
            if (distance + route[i].distance >= best.distance)
                continue;
            if (distance <= EndpointTolerance)
                best = route[i];
            else if (on_ground ? UnitTerrainLimit(world_, from, ends_[i], radius) >= 1.f :
                                 SameDeck(from, ends_[i]))
                best = {ends_[i], distance + route[i].distance, false};
        }
        return best;
    }

    bool OnGround(Vec3 point) const { return point.z <= fort_.center.z; }

    bool SameDeck(Vec3 a, Vec3 b) const {
        return a.z > fort_.center.z && a.z == b.z && FortressDeckMeleePath(world_, a, b);
    }

private:
    std::vector<DeckDestination> RouteToDeck(bool descend = false) const {
        const auto count = ends_.size();
        std::vector<DeckDestination> route(count);
        for (size_t i = 0; i < count; ++i) {
            if (descend) {
                if (OnGround(ends_[i]))
                    route[i] = {ends_[i], 0.f, false};
                continue;
            }
            for (const auto *unit : garrison_) {
                const auto point = unit->pose.position;
                const float distance = Distance(ends_[i], point);
                if (distance < route[i].distance && SameDeck(ends_[i], point))
                    route[i] = {point, distance, false};
            }
        }
        std::vector<bool> visited(count);
        for (size_t step = 0; step < count; ++step) {
            size_t nearest = count;
            for (size_t i = 0; i < count; ++i)
                if (!visited[i] && route[i].distance < (nearest == count ? NoRoute : route[nearest].distance))
                    nearest = i;
            if (nearest == count)
                break;
            visited[nearest] = true;
            for (size_t i = 0; i < count; ++i) {
                const float distance = route[nearest].distance + edges_[nearest][i];
                if (distance < route[i].distance)
                    route[i] = {ends_[nearest], distance, nearest == (i ^ 1)};
            }
        }
        return route;
    }

    const World &world_;
    const MarchFortress &fort_;
    std::vector<DeckLink> links_;
    std::vector<Vec3> ends_;
    std::vector<const UnitState *> courtyard_, garrison_;
    std::vector<std::vector<float>> edges_;
    std::vector<DeckDestination> advance_, descend_;
};

float CourtyardBodyRadius(const RegimentState &regiment, const UnitState &unit, const LocalMelee *contact) {
    return contact ? contact->BodyRadius(unit) : regiment.formation.body_radius_m;
}

DeckDestination CourtyardEnemy(const DeckRoutes &routes, Vec3 from, float radius, bool use_ladder) {
    if (!routes.OnGround(from))
        return routes.Choose(from, radius, !routes.HasDeckEnemy());
    if (use_ladder && routes.HasDeckEnemy()) {
        const auto goal = routes.Choose(from, radius, false);
        if (goal.distance != NoRoute)
            return goal;
    }
    if (const auto *target = routes.GroundEnemy(from, radius))
        return {target->pose.position, Distance(from, target->pose.position), false};
    return {};
}

void MoveCourtyardFile(World &world, UnitState &unit, const DeckRoutes &routes, DeckDestination goal,
                       float radius, float dt, const LocalMelee *contact) {
    const auto from = unit.pose.position;
    const auto delta = goal.point - from;
    const float gap = Length(delta);
    if (goal.distance == NoRoute || gap < .00001f)
        return;
    unit.pose.yaw = std::atan2(delta.y, delta.x);
    if (contact && contact->HoldForWindup(unit))
        return;
    const float step = goal.climbing ? std::abs(delta.z) > .0001f
        ? gap * (world.scenario.fortress->walk_height * dt / (.05f * FortressAssaultClimbTicks)) /
            std::abs(delta.z)
        : gap : unit.speed * dt;
    auto next = step >= gap - .0001f ? goal.point : from + delta * (step / gap);
    if (goal.climbing) {
        if (std::ranges::any_of(world.units, [&](const UnitState &other) {
                if (&other == &unit || !other.alive)
                    return false;
                const auto point = other.pose.position;
                const float clearance = radius + (contact ? contact->BodyRadius(other) : radius);
                const float distance = Distance(next, point);
                return distance < clearance && distance + .00001f < Distance(from, point);
            }))
            return;
    } else {
        if (contact)
            next = contact->Constrain(unit, next, unit.speed, dt);
        if (routes.OnGround(from)) {
            next = from + (next - from) * UnitTerrainLimit(world, from, next, radius);
        } else if (!routes.SameDeck(from, next)) {
            return;
        }
    }
    unit.pose.position = next;
}
} // namespace

void AdvanceIncomingCourtyardFiles(World &world, const RegimentState &regiment, std::span<const UnitId> files,
                                   float dt, const LocalMelee *contact) {
    if (files.empty())
        return;
    const DeckRoutes routes(world);
    for (const auto id : files) {
        auto &unit = *FindUnit(world, id);
        const auto from = unit.pose.position;
        const float radius = CourtyardBodyRadius(regiment, unit, contact);
        auto goal = CourtyardEnemy(routes, from, radius, !routes.HasCourtyardEnemy() ||
                                   (regiment.units.size() > 1 && unit.slot_index % 2));
        if (goal.distance == NoRoute && routes.OnGround(from))
            goal = {unit.slot.position, Distance(from, unit.slot.position), false};
        MoveCourtyardFile(world, unit, routes, goal, radius, dt, contact);
    }
}

std::vector<bool> AdvanceCourtyardAssault(World &world, float dt, const LocalMelee *contact) {
    if (!world.scenario.fortress || world.siege_segments.empty())
        return {};
    std::vector<bool> moved(world.regiments.size());
    std::optional<DeckRoutes> routes;
    const float ground = world.scenario.fortress->center.z;
    for (auto &regiment : world.regiments) {
        if (regiment.wall_detachment || !IsSiegeAttacker(world, regiment.team) || IsInwardAssaultTransit(world, regiment))
            continue;
        const auto eligible = [&](const UnitState &unit) {
            return unit.control != ControlMode::PlayerControlled && unit.troop != UnitTroop::Mounted &&
                unit.platform == BattlePlatform::None && !IsSiegeEquipmentCrew(world, unit.id);
        };
        const bool autonomous = UsesCourtyardAssault(world, regiment);
        const auto *targeted = CourtyardAttackTarget(world, regiment);
        const bool returning = !autonomous && std::ranges::any_of(regiment.units, [&](UnitId id) {
            const auto &unit = *FindUnit(world, id);
            return unit.pose.position.z > ground && eligible(unit);
        });
        if (!autonomous && !targeted && !returning)
            continue;
        if (!routes)
            routes.emplace(world);
        if (regiment.fortress_transit)
            regiment.fortress_transit->progress_tick = world.tick;
        moved[&regiment - world.regiments.data()] = true;
        Vec3 center{};
        unsigned grounded = 0;
        unsigned file = 0;
        for (const auto id : regiment.units) {
            auto &unit = *FindUnit(world, id);
            if (!eligible(unit))
                continue;
            const auto from = unit.pose.position;
            const bool on_ground = routes->OnGround(from);
            const float radius = CourtyardBodyRadius(regiment, unit, contact);
            DeckDestination goal;
            if (!on_ground)
                goal = routes->Choose(from, radius, returning || !routes->HasDeckEnemy());
            else if (returning)
                goal = routes->ClearLadderFoot(from, radius, unit.slot_index);
            else if (targeted && (!unit.archer || regiment.order->type == OrderType::MeleeAssault))
                goal = {targeted->pose.position, Distance(from, targeted->pose.position), false};
            else if (autonomous && !unit.archer) {
                const bool stairs = !routes->HasCourtyardEnemy() || (regiment.units.size() > 1 && file % 2);
                ++file;
                goal = CourtyardEnemy(*routes, from, radius, stairs);
            } else if (autonomous && unit.archer) {
                // Transit finishes once the last file clears the passage. Bows
                // still moving to their courtyard posts must clear the approach
                // for the next company before settling to fire.
                goal = {unit.slot.position, Distance(from, unit.slot.position), false};
            }
            MoveCourtyardFile(world, unit, *routes, goal, radius, dt, contact);
            if ((autonomous || targeted) && unit.slot_index < regiment.slots.size()) {
                if (!autonomous || !unit.archer)
                    unit.slot = regiment.slots[unit.slot_index] = unit.pose;
                if (unit.control == ControlMode::Returning)
                    unit.control = ControlMode::FormationControlled;
            }
            if (routes->OnGround(unit.pose.position)) {
                center = center + unit.pose.position;
                ++grounded;
            }
        }
        if ((autonomous || targeted) && grounded)
            regiment.pose.position = center * (1.f / grounded);
    }
    return moved;
}
} // namespace battle
