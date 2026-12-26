#include "Heroism.h"
#include "Fortress.h"
#include "FortressBodies.h"
#include "LocalMelee.h"
#include "PassageTraffic.h"
#include "MagicRules.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
#include <memory>

namespace battle {
FortressBodies::Cell FortressBodies::CellAt(Vec3 point) {
    constexpr double CellLimit = 1'000'000'000;
    const auto cell = [&](double value) { return int64_t(std::clamp(std::floor(value * .5), -CellLimit, CellLimit)); };
    return {cell(point.x), cell(point.y)};
}

uint64_t FortressBodies::Key(Cell cell) {
    return (uint64_t(uint32_t(cell.first)) << 32) | uint32_t(cell.second);
}

bool FortressBodies::InVicinity(Vec3 point, float radius) const {
    return !vicinity_ || (point.x + radius >= vicinity_->min_x && point.x - radius <= vicinity_->max_x &&
                          point.y + radius >= vicinity_->min_y && point.y - radius <= vicinity_->max_y);
}

FortressBodies::FortressBodies(const World &world, const LocalMelee *contact, std::optional<Obstacle> vicinity)
    : world_(world), vicinity_(vicinity), radii_(world.units.size()) {
    RegimentId cached_regiment{};
    float cached_radius = .25f;
    for (const auto &unit : world.units) {
        if (!unit.alive)
            continue;
        if (unit.regiment != cached_regiment) {
            cached_regiment = unit.regiment;
            const auto *regiment = FindRegiment(world, cached_regiment);
            cached_radius = regiment ? regiment->formation.body_radius_m : .25f;
        }
        const auto contact_radius = contact ? contact->BodyRadius(unit) : 0.f;
        const auto radius = contact_radius > 0.f ? contact_radius : cached_radius;
        radii_[&unit - world.units.data()] = radius;
        max_radius_ = std::max(max_radius_, radius);
        if (InVicinity(unit.pose.position, radius))
            cells_[Key(CellAt(unit.pose.position))].push_back(&unit);
    }
}

float FortressBodies::Radius(const UnitState &unit) const {
    return radii_[&unit - world_.units.data()];
}

template<class Predicate> bool FortressBodies::Visit(Obstacle bounds, Predicate predicate) const {
    const auto [left, near] = CellAt({bounds.min_x, bounds.min_y, 0.f});
    const auto [right, far] = CellAt({bounds.max_x, bounds.max_y, 0.f});
    if (double(right - left + 1) * double(far - near + 1) > double(cells_.size()) * 4.) {
        return std::ranges::any_of(cells_, [&](const auto &cell) {
            return std::ranges::any_of(cell.second, predicate);
        });
    }
    for (auto x = left; x <= right; ++x)
        for (auto y = near; y <= far; ++y)
            if (const auto cell = cells_.find(Key({x, y})); cell != cells_.end() &&
                std::ranges::any_of(cell->second, predicate))
                return true;
    return false;
}

bool FortressBodies::Occupied(const UnitState &unit, Vec3 point, float margin) const {
    const float reach = Radius(unit) + max_radius_ + margin;
    return Visit({point.x - reach, point.y - reach, point.x + reach, point.y + reach}, [&](const auto *other) {
        const float gap = Radius(unit) + Radius(*other) + margin;
        const auto delta = other->pose.position - point;
        return other != &unit && other->alive && Dot(delta, delta) < gap * gap;
    });
}

float FortressBodies::MoveLimit(const UnitState &unit, Vec3 to, float margin) const {
    return MoveLimit(unit, unit.pose.position, to, margin);
}

float FortressBodies::MoveLimit(const UnitState &unit, Vec3 from, Vec3 to, float margin) const {
    const auto travel = to - from;
    const float length_squared = Dot(travel, travel);
    if (length_squared == 0.f)
        return 1.f;
    const float reach = Radius(unit) + max_radius_ + margin;
    const Obstacle bounds{std::min(from.x, to.x) - reach, std::min(from.y, to.y) - reach,
                          std::max(from.x, to.x) + reach, std::max(from.y, to.y) + reach};
    float limit = 1.f;
    Visit(bounds, [&](const auto *other) {
        if (other == &unit || !other->alive)
            return false;
        const auto offset = from - other->pose.position;
        const float approach = Dot(offset, travel);
        if (approach >= 0.f)
            return false;
        const float separation = Dot(offset, offset);
        const float radius = Radius(unit) + Radius(*other) + margin;
        // A saved overlap can open up, but a move may not deepen it.
        const float clearance_squared = std::min(radius * radius, separation);
        const float discriminant = approach * approach - length_squared * (separation - clearance_squared);
        if (discriminant > 0.f) {
            const float entry = (-approach - std::sqrt(discriminant)) / length_squared;
            limit = std::min(limit, std::max(0.f, entry));
        }
        return limit == 0.f;
    });
    return limit;
}

void FortressBodies::Move(UnitState &unit, Vec3 to) {
    const auto before = Key(CellAt(unit.pose.position)), after = Key(CellAt(to));
    const auto was_local = InVicinity(unit.pose.position, Radius(unit));
    const auto is_local = InVicinity(to, Radius(unit));
    if (before != after || was_local != is_local) {
        if (auto cell = cells_.find(before); cell != cells_.end()) {
            std::erase(cell->second, &unit);
            if (cell->second.empty())
                cells_.erase(cell);
        }
        if (is_local)
            cells_[after].push_back(&unit);
    }
    unit.pose.position = to;
}

size_t FortressBodies::Count(Obstacle bounds, float height, float tolerance) const {
    const auto on_bay = [&](const UnitState &unit) {
        const auto point = unit.pose.position;
        return unit.alive && std::abs(point.z - height) <= tolerance &&
            point.x >= bounds.min_x && point.x <= bounds.max_x &&
            point.y >= bounds.min_y && point.y <= bounds.max_y;
    };
    // Custom wall bays can extend past the equipment's local movement index.
    if (!InVicinity({bounds.min_x, bounds.min_y, height}, 0.f) ||
        !InVicinity({bounds.max_x, bounds.max_y, height}, 0.f))
        return size_t(std::ranges::count_if(world_.units, on_bay));

    size_t count = 0;
    Visit(bounds, [&](const auto *unit) {
        count += on_bay(*unit);
        return false;
    });
    return count;
}

std::vector<const UnitState *> FortressBodies::Nearby(Vec3 center, float reach) const {
    std::vector<const UnitState *> nearby;
    Visit({center.x - reach, center.y - reach, center.x + reach, center.y + reach}, [&](const auto *unit) {
        const auto point = unit->pose.position;
        if (unit->alive && std::abs(point.x - center.x) <= reach && std::abs(point.y - center.y) <= reach)
            nearby.push_back(unit);
        return false;
    });
    return nearby;
}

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
            if (world.scenario.fortress && !unit.ammunition && UsesFootBow(unit))
                unit.ammunition = unit.ammunition_remaining = DefaultFortressBowAmmunition;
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
            UsesFortressGateDefense(world, reserve) ||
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

bool FortressAssaultOrdersOverride(const World &w, const RegimentState &regiment) {
    const auto overrides = [&](const Order &order) {
        const bool withdrawal = IsWithdrawing(order.type);
        const bool player_order = order.player_direct || order.priority >= PlayerOrderPriority;
        return (player_order || withdrawal) &&
            (!order.expiry_tick || order.expiry_tick > w.tick) &&
            (order.status == OrderStatus::Pending || order.status == OrderStatus::Active ||
             (withdrawal && (order.status == OrderStatus::Completed ||
                             (player_order && order.status == OrderStatus::Failed))));
    };
    return regiment.panic || regiment.following_officer || IsDeploying(w, regiment) ||
        (regiment.order && overrides(*regiment.order)) ||
        std::ranges::any_of(w.pending_orders, [&](const Order &order) {
            return order.recipient == regiment.id && overrides(order);
        });
}

bool WithinDaykanWallPost(const World &world, Vec3 post, Vec3 point) {
    return Distance(post, point) <= DaykanWallGuardRadiusM && SiegeSegmentAt(world, post) == SiegeSegmentAt(world, point) &&
        FortressDeckMeleePath(world, post, point);
}

bool FortressWallBay::Contains(Vec3 point) const {
    return std::abs(point.z - height) <= .18f && point.x >= bounds.min_x && point.x <= bounds.max_x &&
        point.y >= bounds.min_y && point.y <= bounds.max_y;
}

std::vector<FortressWallBay> FortressWallBays(const World &world) {
    if (!world.scenario.fortress)
        return {};
    const auto &fort = *world.scenario.fortress;
    std::vector<FortressWallBay> bays;
    for (size_t i = 0; i < world.siege_segments.size(); ++i) {
        const auto &spec = world.scenario.siege_segments[i];
        if (world.siege_segments[i].remaining_hits && spec.kind == SiegeSegmentKind::Wall)
            bays.push_back({spec.bounds, fort.center.z + fort.walk_height});
    }
    if (const auto court = ActivePalaepaphosCourt(fort, world.scenario.obstacles)) {
        const auto shoulder = [&](float left, float near, float right, float far) {
            const auto lo = court->Point(left, near), hi = court->Point(right, far);
            bays.push_back({{lo.x, lo.y, hi.x, hi.y}, fort.center.z + fort.walk_height});
        };
        // The two wings of the gate court connect the wall walks to the roof ladders.
        shoulder(3.75f, -7.5f, 7.5f, -2.5f);
        shoulder(-7.5f, 2.5f, -3.75f, 7.5f);
        shoulder(-7.5f, -2.5f, -5.5f, 2.5f);
        shoulder(5.5f, -2.5f, 7.5f, 2.5f);
    }
    if (!fort.castle_town)
        return bays;
    const float scale = fort.wall_half_thickness / .8f;
    for (const auto &deck : MarchAuxiliaryFortressDecks(fort)) {
        if (deck.kind != MarchFortressDeckKind::Rampart && deck.kind != MarchFortressDeckKind::Passage)
            continue;
        const auto lo = (deck.center - deck.half_extent) * scale;
        const auto hi = (deck.center + deck.half_extent) * scale;
        bays.push_back({{lo.x, lo.y, hi.x, hi.y}, fort.center.z + deck.center.z * scale});
    }
    return bays;
}

std::optional<size_t> FortressWallBayAt(std::span<const FortressWallBay> bays, Vec3 point) {
    std::optional<size_t> nearest;
    float best = std::numeric_limits<float>::max();
    for (size_t i = 0; i < bays.size(); ++i) {
        if (!bays[i].Contains(point))
            continue;
        const auto &b = bays[i].bounds;
        const auto delta = point - Vec3{.5f * (b.min_x + b.max_x), .5f * (b.min_y + b.max_y), bays[i].height};
        const float gap = Dot(delta, delta);
        if (gap < best) {
            nearest = i;
            best = gap;
        }
    }
    return nearest;
}

static bool ActsInsideDaykanCurtain(const World &world, const RegimentState &regiment, Vec3 position) {
    const auto &fort = *world.scenario.fortress;
    return fort.castle_town && !regiment.fortress_transit &&
        InDaykanOuterCurtain(fort, position, fort.wall_half_thickness) &&
        !InDaykanOuterCurtain(fort, regiment.pose.position, -fort.wall_half_thickness) &&
        !FortressAssaultOrdersOverride(world, regiment);
}

static bool ActsInsideFortressCourtyard(const World &world, const RegimentState &regiment, Vec3 position) {
    const auto &fort = *world.scenario.fortress;
    return !regiment.fortress_transit && InFortressCourtyard(fort, position) &&
        !InFortressCourtyard(fort, regiment.pose.position) && !FortressAssaultOrdersOverride(world, regiment);
}

bool IsFortressAssaultTrooper(const World &world, const UnitState &unit) {
    const auto &fort = world.scenario.fortress;
    if (!fort ||
        !unit.alive || unit.control == ControlMode::PlayerControlled || unit.troop == UnitTroop::Mounted ||
        unit.platform != BattlePlatform::None)
        return false;
    const bool above_ground = unit.pose.position.z > fort->center.z;
    if (!above_ground && !InFortressCourtyard(*fort, unit.pose.position) &&
        !InDaykanOuterCurtain(*fort, unit.pose.position, fort->wall_half_thickness))
        return false;
    const auto *regiment = FindRegiment(world, unit.regiment);
    return regiment && !regiment->wall_detachment && IsSiegeAttacker(world, regiment->team) &&
        (above_ground || ActsInsideFortressCourtyard(world, *regiment, unit.pose.position) ||
            ActsInsideDaykanCurtain(world, *regiment, unit.pose.position));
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

std::vector<FortressRoofLadder> FortressRoofLadderPaths(const MarchFortress &fort) {
    std::vector<FortressRoofLadder> ladders;
    const Vec3 walk{0.f, 0.f, fort.walk_height};
    const Vec3 roof{0.f, 0.f, MarchFortressTowerWalkHeight(fort)};
    const float half = MarchFortressTowerHalfWidth(fort);
    for (const auto corner : MarchFortressTowers(fort)) {
        for (const auto inward : {Vec3{corner.x < fort.center.x ? 1.f : -1.f, 0.f, 0.f},
                                  Vec3{0.f, corner.y < fort.center.y ? 1.f : -1.f, 0.f}})
            ladders.emplace_back(corner + inward * (half + .02f) + walk,
                                 corner + inward * (.45f * half) + roof);
    }
    if (const auto court = MarchPalaepaphosCourt(fort)) {
        const Vec3 roof_rise{0.f, 0.f, MarchFortressGateWalkHeight(fort)};
        ladders.emplace_back(court->Point(-6.48f, -2.35f) + walk, court->Point(-6.48f, -3.55f) + roof_rise);
        ladders.emplace_back(court->Point(4.5f, -4.5f) + walk, court->Point(3.05f, -4.5f) + roof_rise);
        return ladders;
    }
    const auto gate = MarchFortressGatehouse(fort);
    for (const float side : {-1.f, 1.f}) {
        const Vec3 edge{fort.center.x - fort.half_width, side < 0.f ? gate.min_y : gate.max_y, fort.center.z};
        ladders.emplace_back(edge + Vec3{0.f, side * .02f, walk.z},
                             edge + Vec3{0.f, -side * .30f * half, MarchFortressGateWalkHeight(fort)});
    }
    const float scale = fort.wall_half_thickness / .8f;
    const auto point = [scale, &fort](Vec3 p) { return p * scale + Vec3{0.f, 0.f, fort.center.z}; };
    for (const auto &deck : MarchAuxiliaryFortressDecks(fort)) {
        const Vec3 center{deck.center.x, deck.center.y, 4.8f};
        switch (deck.kind) {
        case MarchFortressDeckKind::RoundTower:
            ladders.emplace_back(point(center), point(deck.center - Forward(deck.outward_yaw) * .85f));
            break;
        case MarchFortressDeckKind::Gatehouse: {
            const Vec3 along = Right(deck.outward_yaw);
            for (float side : {-1.f, 1.f})
                ladders.emplace_back(point(center + along * (side * 2.58f)),
                                     point(deck.center + along * (side * 1.15f)));
            break;
        }
        case MarchFortressDeckKind::SquareTower: {
            // The straight tower has an arched passage, a solid crown and a
            // parapet. Keep the rails outside, cross above the stone and step down inside.
            constexpr float Foot = 3.52f, Tip = 3.23f, Landing = 1.72f;
            constexpr Vec3 ParapetClearance{0.f, 0.f, 1.27f};
            for (float side : {-1.f, 1.f}) {
                const Vec3 toward_wall = Right(deck.outward_yaw) * side;
                const auto landing = deck.center + toward_wall * Landing;
                const auto tip = deck.center + toward_wall * Tip + ParapetClearance;
                ladders.push_back({point(center + toward_wall * Foot), point(landing),
                                   std::array{point(tip), point(landing + ParapetClearance)}});
            }
            break;
        }
        default:
            break;
        }
    }
    if (fort.terraced_keep) {
        ladders.emplace_back(point({57.5f, 23.2f, 0.f}), point({57.5f, 20.95f, 7.58f}));
        ladders.emplace_back(point({55.8f, 15.2f, 7.58f}), point({53.6f, 15.2f, 15.16f}));
    }
    return ladders;
}

std::vector<std::pair<Vec3, Vec3>> FortressRoofLadders(const MarchFortress &fort) {
    std::vector<std::pair<Vec3, Vec3>> landings;
    for (const auto &ladder : FortressRoofLadderPaths(fort))
        landings.emplace_back(ladder.lower, ladder.upper);
    return landings;
}

std::vector<std::pair<Vec3, Vec3>> FortressGroundStairs(const MarchFortress &fort) {
    if (!fort.castle_town)
        return {};
    const float scale = fort.wall_half_thickness / .8f;
    const auto point = [scale, &fort](Vec3 p) { return p * scale + Vec3{0.f, 0.f, fort.center.z}; };
    return {{point({-39.4f, -40.f, 0.f}), point({-49.7f, -40.f, 4.8f})},
            {point({-16.f, 54.4f, 0.f}), point({-16.f, 64.7f, 4.8f})},
            {point({44.4f, -49.f, 0.f}), point({54.7f, -49.f, 4.8f})}};
}

namespace {
constexpr float NoRoute = std::numeric_limits<float>::max();
constexpr float EndpointTolerance = .002f;
constexpr float LadderLandingRise = 1.5f;
constexpr float LadderLandingWidth = 1.05f;
constexpr Tick ClimbWatchInterval = 40;
constexpr Tick ClimbRecoveryInterval = 2 * ClimbWatchInterval;
constexpr float ClimbProgress = .12f;
constexpr float LegacyLadderRecoveryReachM = 1.5f;

bool ShareFortressDeck(const World &world, Vec3 from, Vec3 to) {
    const float ground = world.scenario.fortress->center.z;
    return from.z > ground && to.z > ground && FortressDeckMeleePath(world, from, to);
}

const Order *DirectedDeckOrder(const World &world, const RegimentState &regiment) {
    if (regiment.panic || regiment.following_officer || IsDeploying(world, regiment) || !regiment.order)
        return nullptr;
    const auto &order = *regiment.order;
    if (order.status != OrderStatus::Active || !IsAttacking(order.type) ||
        (!order.player_direct && order.priority < PlayerOrderPriority) ||
        (order.expiry_tick && world.tick >= order.expiry_tick))
        return nullptr;
    const auto on_enemy_deck = [&](const UnitState &unit) {
        const auto point = unit.pose.position;
        return unit.alive && UnitTeam(world, unit) != regiment.team &&
            point.z > world.scenario.fortress->center.z && FortressDeckMeleePath(world, point, point);
    };
    if (order.target_unit) {
        const auto *unit = FindUnit(world, order.target_unit);
        return unit && on_enemy_deck(*unit) ? &order : nullptr;
    }
    const auto *target = FindRegiment(world, order.target_regiment);
    return target && std::ranges::any_of(target->units, [&](UnitId id) {
        return on_enemy_deck(*FindUnit(world, id));
    }) ? &order : nullptr;
}

struct DeckLink {
    Vec3 lower, upper;
    bool connected{};
    std::optional<std::array<Vec3, 2>> roof_lip{};

    std::array<Vec3, 4> RoofPath() const {
        return {lower, roof_lip->front(), roof_lip->back(), upper};
    }

    float Length() const {
        return roof_lip ? Distance(lower, roof_lip->front()) + Distance(roof_lip->front(), roof_lip->back()) +
            Distance(roof_lip->back(), upper) : Distance(lower, upper);
    }
};

struct DeckDestination {
    Vec3 point{};
    float distance{NoRoute};
    bool climbing{};
    std::optional<Vec3> onward{};
    bool roof_climb{};
    std::optional<Vec3> toward_tower{};
    bool recover_old_climb{};
    std::optional<size_t> departure{};
    std::optional<Vec3> ground_anchor{}, ground_onward{};
    bool reserved_landing{};
    const UnitState *enemy{};
    std::optional<size_t> climb_entry{};
};

struct LandingClaim {
    Vec3 point;
    float radius;
};

std::optional<Vec3> ClearDeckLanding(const World &world, const FortressBodies &bodies,
                                     const UnitState &unit, float radius, Vec3 landing, std::optional<Vec3> onward,
                                     std::optional<Vec3> toward_tower,
                                     std::span<const LandingClaim> claims = {}) {
    const auto clear = [&](Vec3 point) {
        return std::ranges::none_of(claims, [&](const LandingClaim &claim) {
            return Distance(claim.point, point) < radius + claim.radius;
        }) && !bodies.Occupied(unit, point);
    };
    if (clear(landing))
        return landing;
    std::optional<Vec3> best;
    std::pair best_cost{NoRoute, NoRoute};
    const float spacing = std::max(.52f, 2.f * radius + .035f);
    for (const Vec3 axis : {Vec3{1.f, 0.f, 0.f}, Vec3{-1.f, 0.f, 0.f},
                            Vec3{0.f, 1.f, 0.f}, Vec3{0.f, -1.f, 0.f}}) {
        for (float lateral : {spacing, LadderLandingWidth}) {
            if (lateral > LadderLandingWidth)
                continue;
            const auto shoulder = landing + axis * lateral;
            if (toward_tower && Dot(shoulder - landing, *toward_tower) > EndpointTolerance)
                continue;
            const auto cost = std::pair{onward ? Distance(shoulder, *onward) : 0.f,
                                        Distance(unit.pose.position, shoulder)};
            if (cost < best_cost && ShareFortressDeck(world, landing, shoulder) && clear(shoulder)) {
                best = shoulder;
                best_cost = cost;
            }
        }
    }
    return best;
}

bool OnClimb(const DeckLink &link, Vec3 point) {
    const auto near_segment = [&](Vec3 from, Vec3 to) {
        const auto leg = to - from;
        const float t = std::clamp(Dot(point - from, leg) / Dot(leg, leg), 0.f, 1.f);
        const auto limit = std::min(std::abs(point.z - link.lower.z), std::abs(point.z - link.upper.z)) <=
            LadderLandingRise ? LadderLandingWidth : EndpointTolerance;
        return Distance(point, from + leg * t) <= limit;
    };
    if (Distance(point, link.lower) <= EndpointTolerance || Distance(point, link.upper) <= EndpointTolerance)
        return false;
    if (!link.roof_lip)
        return point.z > link.lower.z && point.z < link.upper.z && near_segment(link.lower, link.upper);
    const auto path = link.RoofPath();
    return point.z >= link.lower.z && point.z <= path[1].z &&
        (near_segment(path[0], path[1]) || near_segment(path[1], path[2]) || near_segment(path[2], path[3]));
}

bool OnSurvivingRampartLadder(const World &world, const DeckLink &link, Vec3 point) {
    return link.lower.z > world.scenario.fortress->center.z && OnClimb(link, point) &&
        (link.connected || ShareFortressDeck(world, link.upper, link.upper));
}

struct DeckAdvance {
    std::vector<const UnitState *> targets;
    std::vector<DeckDestination> route;
    std::vector<Vec3> posts;
};

struct DeckDescents {
    std::vector<DeckDestination> clear, available;
};

struct RampartDefensePost {
    Vec3 center;
    std::vector<Vec3> seats;
    std::optional<GatehouseRoof> roof;
    float priority;
    bool threatened;
    size_t occupants{}, incoming{};
    std::optional<DeckAdvance> approach;

    bool Contains(Vec3 point) const {
        return roof ? OnGatehouseRoof(*roof, point, .12f) :
            std::abs(center.z - point.z) <= .12f && Distance(center, point) <= 3.f;
    }
};

float GateShoulderReach(float scale) {
    return std::hypot(5.f * scale, std::max(8.f, 5.5f * scale)) + .5f;
}

RampartDefensePost GateDefensePost(const World &world, uint32_t gate, const GatehouseRoof &roof,
                                   float priority, bool threatened) {
    auto post = RampartDefensePost{roof.center, {}, roof, priority, threatened};
    for (const auto point : GatehouseGuardPosts(world, gate, roof))
        if (ShareFortressDeck(world, roof.center, point))
            post.seats.push_back(point);
    return post;
}

size_t DefensePostOccupants(const World &world, const FortressBodies &bodies, const RampartDefensePost &post) {
    const float reach = post.roof ? Distance(post.seats.front(), post.center) * 2.f : 3.f;
    return size_t(std::ranges::count_if(bodies.Nearby(post.center, reach), [&](const UnitState *unit) {
        return UnitTeam(world, *unit) == world.scenario.fortress->defending_team && post.Contains(unit->pose.position);
    }));
}

struct DeckTopology {
    std::vector<DeckLink> links;
    std::vector<Vec3> ends;
    std::vector<std::pair<uint32_t, GatehouseRoof>> gates;
    std::vector<std::vector<float>> edges;
    std::vector<size_t> rampart_components;
    std::vector<size_t> damaged_rampart_ladders;
    std::vector<FortressWallBay> bays;
    std::vector<std::vector<size_t>> adjacent_bays;
    float longest_climb{};
    struct ReverseRoute {
        std::vector<Vec3> targets;
        std::vector<DeckDestination> route;
    };
    mutable std::vector<ReverseRoute> reverse_routes;

    explicit DeckTopology(const World &world) : bays(FortressWallBays(world)) {
        const auto &fort = *world.scenario.fortress;
        const auto append = [&](Vec3 lower, Vec3 upper, std::optional<std::array<Vec3, 2>> roof_lip = {}) {
            if (Distance(lower, upper) < EndpointTolerance)
                return;
            const bool upper_supported = FortressDeckMeleePath(world, upper, upper);
            const bool connected = upper_supported &&
                (lower.z == fort.center.z || FortressDeckMeleePath(world, lower, lower));
            if (upper_supported && !connected && lower.z > fort.center.z)
                damaged_rampart_ladders.push_back(links.size());
            links.push_back({lower, upper, connected, roof_lip});
            if (connected)
                longest_climb = std::max(longest_climb, links.back().Length());
            ends.push_back(lower);
            ends.push_back(upper);
        };
        for (size_t i = 0; i < fort.ladder_feet.size(); ++i)
            append(fort.ladder_feet[i], fort.ladder_tops[i]);
        for (const auto &[lower, upper] : FortressGroundStairs(fort))
            append(lower, upper);
        for (const auto &ladder : FortressRoofLadderPaths(fort))
            append(ladder.lower, ladder.upper, ladder.roof_lip);
        for (uint32_t id = 1; id <= world.siege_segments.size(); ++id)
            if (const auto roof = FortressGatehouseRoof(world, id))
                gates.emplace_back(id, *roof);
        // The gate court turns at each shoulder. A straight line from the
        // curtain to its roof ladder would cut across the air outside that walk.
        if (const auto court = ActivePalaepaphosCourt(fort, world.scenario.obstacles)) {
            const Vec3 walk{0.f, 0.f, fort.walk_height};
            for (const auto [along, depth] : {std::pair{-7.5f, 0.f}, std::pair{-6.5f, 2.5f},
                                            std::pair{7.5f, 0.f}, std::pair{6.5f, -2.5f}})
                ends.push_back(court->Point(along, depth) + walk);
        }
        const auto count = ends.size();
        edges.resize(count, std::vector<float>(count, NoRoute));
        for (size_t a = 0; a < count; ++a) {
            const bool ladder = a / 2 < links.size();
            if (ladder && links[a / 2].connected)
                edges[a][a ^ 1] = links[a / 2].Length();
            for (size_t b = a + 1; b < count; ++b) {
                if ((ladder && b == (a ^ 1)) || !ShareFortressDeck(world, ends[a], ends[b]))
                    continue;
                edges[a][b] = edges[b][a] = Distance(ends[a], ends[b]);
            }
        }
        rampart_components.resize(count, count);
        std::vector<size_t> connected;
        for (size_t i = 0; i < count; ++i) {
            if (ends[i].z <= fort.center.z || rampart_components[i] != count)
                continue;
            rampart_components[i] = i;
            connected.push_back(i);
            while (!connected.empty()) {
                const auto current = connected.back();
                connected.pop_back();
                for (size_t j = 0; j < count; ++j) {
                    if (ends[j].z > fort.center.z && rampart_components[j] == count && edges[current][j] < NoRoute) {
                        rampart_components[j] = i;
                        connected.push_back(j);
                    }
                }
            }
        }
        adjacent_bays.resize(bays.size());
        for (size_t i = 0; i < bays.size(); ++i) {
            const auto &a = bays[i].bounds;
            for (size_t j = i + 1; j < bays.size(); ++j) {
                const auto &b = bays[j].bounds;
                if (std::abs(bays[i].height - bays[j].height) > .002f ||
                    a.min_x > b.max_x + .002f || b.min_x > a.max_x + .002f ||
                    a.min_y > b.max_y + .002f || b.min_y > a.max_y + .002f)
                    continue;
                adjacent_bays[i].push_back(j);
                adjacent_bays[j].push_back(i);
            }
        }
    }
};

// Deck support uses the fortress layout, live segment presence/bounds and the
// court's obstacle signature. Exterior ladders and towers stay in the
// equipment system: deploying one does not create an edge in this graph.
std::shared_ptr<const DeckTopology> GetDeckTopology(const World &world) {
    struct Segment {
        Obstacle bounds;
        SiegeSegmentKind kind;
        bool intact;
    };
    struct CachedTopology {
        MarchFortress fort;
        std::vector<Obstacle> obstacles;
        std::vector<Segment> segments;
        std::shared_ptr<const DeckTopology> topology;
    };
    static thread_local CachedTopology cache;
    const auto &fort = *world.scenario.fortress;
    const auto segment = [&](size_t i) {
        const auto &spec = world.scenario.siege_segments[i];
        return Segment{spec.bounds, spec.kind, world.siege_segments[i].remaining_hits != 0};
    };
    if (cache.topology && cache.fort == fort && cache.obstacles == world.scenario.obstacles &&
        cache.segments.size() == world.siege_segments.size()) {
        bool match = true;
        for (size_t i = 0; i < cache.segments.size() && match; ++i) {
            const auto current = segment(i);
            const auto &saved = cache.segments[i];
            match = current.bounds == saved.bounds && current.kind == saved.kind && current.intact == saved.intact;
        }
        if (match)
            return cache.topology;
    }
    CachedTopology next{fort, world.scenario.obstacles, {}, std::make_shared<DeckTopology>(world)};
    next.segments.reserve(world.siege_segments.size());
    for (size_t i = 0; i < world.siege_segments.size(); ++i)
        next.segments.push_back(segment(i));
    cache = std::move(next);
    return cache.topology;
}

class DeckRoutes {
    struct GateGuard {
        UnitId id;
        Vec3 point;
        bool holding;
    };

    static Vec3 BayCenter(const FortressWallBay &bay) {
        const auto &bounds = bay.bounds;
        return {.5f * (bounds.min_x + bounds.max_x), .5f * (bounds.min_y + bounds.max_y), bay.height};
    }

    Vec3 YardPoint(const UnitState &unit) const {
        auto point = unit.pose.position;
        point.z = fort_.center.z;
        return point;
    }

public:
    explicit DeckRoutes(const World &world, const Order *ordered = nullptr)
        : world_(world), fort_(*world.scenario.fortress), topology_(GetDeckTopology(world)),
          links_(topology_->links), ends_(topology_->ends),
          courts_(AssaultCourts(fort_)), bays_(topology_->bays), rampart_approach_(ends_.size()) {
        std::vector<const UnitState *> roof_attackers;
        for (const auto &unit : world.units) {
            if (!unit.alive)
                continue;
            if (UnitTeam(world, unit) != fort_.defending_team) {
                if (!ordered && fort_.castle_town && IsSiegeAttacker(world, UnitTeam(world, unit))) {
                    attackers_.push_back(&unit);
                    if (unit.slot.position.z > fort_.center.z)
                        roof_attackers.push_back(&unit);
                }
                continue;
            }
            const auto position = unit.pose.position;
            if (std::abs(position.z - fort_.center.z) <= .18f) {
                if (InFortressCourtyard(fort_, position))
                    courtyard_.push_back(&unit);
                else if (InDaykanOuterCurtain(fort_, position, fort_.wall_half_thickness))
                    outer_yard_.push_back(&unit);
            } else if (position.z > fort_.center.z &&
                     (!ordered || (ordered->target_unit ? unit.id == ordered->target_unit :
                                                          unit.regiment == ordered->target_regiment)) &&
                     FortressDeckMeleePath(world_, position, position))
                garrison_.push_back(&unit);
        }
        if (!ordered && fort_.castle_town) {
            for (size_t i = 0; i < topology_->gates.size(); ++i) {
                const auto &[id, roof] = topology_->gates[i];
                const auto &state = world.siege_segments[id - 1];
                const bool captured = IsCapturedFortressGate(state);
                if (state.remaining_hits || captured)
                    ReadGateGuards(i, roof_attackers, captured);
            }
        }
    }

    const GateGuard *GateGuardPost(UnitId id) const {
        const auto guard = std::ranges::find(guards_, id, &GateGuard::id);
        return guard == guards_.end() ? nullptr : &*guard;
    }

    bool GateGuardSpace(const GatehouseRoof &roof) const {
        return size_t(std::ranges::count_if(guards_, [&](const GateGuard &guard) {
            return OnGatehouseRoof(roof, guard.point, EndpointTolerance);
        })) < FortressGateGuardCount;
    }

    const UnitState *BowTarget(const UnitState &unit, Vec3 from, FireDiscipline discipline,
                               const LocalMelee *contact) const {
        if (!HasProjectileAmmunition(world_, unit) || (contact && contact->DaggerDrawn(unit)))
            return nullptr;
        auto shooter = unit;
        shooter.pose.position = from;
        const UnitState *best = nullptr;
        float nearest = MaxProjectileRange(world_, shooter, discipline);
        for (const auto &enemies : {std::span(courtyard_), std::span(garrison_)}) {
            for (const auto *enemy : enemies) {
                const auto point = enemy->pose.position;
                const auto gap = ProjectileDistance(from, point);
                if (gap >= nearest || !CanAimAt(shooter, *enemy, discipline, contact))
                    continue;
                best = enemy;
                nearest = gap;
            }
        }
        return best;
    }

    bool CoveringRampart(const UnitState &unit, const RegimentState &post, const FortressBodies &bodies,
                         const LocalMelee *contact) const {
        if ((!unit.archer && !unit.ranged_attack) || !HasProjectileAmmunition(world_, unit))
            return false;
        if (post.fire_discipline == FireDiscipline::Cease || IsFireDesignation(post.fire_directive.mode))
            return true;
        if (attackers_.empty() || (contact && contact->DaggerDrawn(unit)))
            return false;
        const auto range = MaxProjectileRange(world_, unit, post.fire_discipline);
        const auto from = unit.pose.position;
        const auto forward = Forward(unit.archer ? unit.slot.yaw : unit.pose.yaw);
        return std::ranges::any_of(bodies.Nearby(unit.pose.position, range), [&](const UnitState *enemy) {
            if (!IsSiegeAttacker(world_, UnitTeam(world_, *enemy)))
                return false;
            const auto point = enemy->pose.position;
            const Vec3 offset{point.x - from.x, point.y - from.y, 0.f};
            // Match AssessLane: a foot shooter covers a 55-degree half-arc,
            // except that Daykan archers can turn to an enemy on their own deck.
            constexpr float InfantryArcCosine = .5735764f;
            const bool in_arc = Dot(forward, offset) + .00001f >= Length(offset) * InfantryArcCosine;
            return (in_arc || (unit.archer && SameDeck(from, point))) &&
                CanAimAt(unit, *enemy, post.fire_discipline, contact);
        });
    }

    DeckDestination ChooseGround(Vec3 from, float radius, const UnitState *ordered_target = nullptr,
                                 bool prefer_deck = false, std::span<const Vec3> excluded = {}) const {
        if (ordered_target) {
            auto point = ordered_target->pose.position;
            point.z = fort_.center.z;
            return GroundPost(from, radius, point);
        }

        std::vector<std::pair<Vec3, DeckDestination>> goals;
        const auto append_ladders = [&](bool need_space_nearby) {
            const auto &advance = Advance();
            for (size_t i = 0; i < ends_.size(); ++i) {
                if (OnGround(ends_[i]) && advance[i].distance != NoRoute &&
                    (!need_space_nearby || GroundLadderHasSpace(from, radius, ends_[i]))) {
                    auto onward = advance[i];
                    if (onward.climbing)
                        onward.departure = i;
                    goals.emplace_back(ends_[i], onward);
                }
            }
        };
        if (prefer_deck) {
            append_ladders(true);
            const auto deck = GroundRoute(from, radius, goals, excluded);
            if (deck.distance != NoRoute)
                return deck;
            goals.clear();
        }
        for (const auto *enemy : courtyard_) {
            const auto point = YardPoint(*enemy);
            // Prefer a deeper objective when the available routes have similar lengths.
            const float penalty = .12f * (100.f - SiegeGroundScore(fort_, courts_, point));
            goals.emplace_back(point, DeckDestination{point, penalty, false});
        }
        if (prefer_deck) {
            const auto court = GroundRoute(from, radius, goals, excluded);
            if (court.distance != NoRoute)
                return court;
            goals.clear();
        }
        // When the courtyard offers no fight, any reachable deck route is worth taking.
        append_ladders(false);
        return GroundRoute(from, radius, goals, excluded);
    }

    DeckDestination OccupyCourt(Vec3 from, float radius, bool outer, std::span<const Vec3> excluded) const {
        // Only advance within an enclosure already reached by this file. The
        // passage controller retains ownership of movement between enclosures.
        for (auto it = courts_.rbegin(); it != courts_.rend(); ++it) {
            if ((it->kind == SiegePotentialKind::OuterCourt) != outer ||
                std::ranges::find(excluded, it->position) != excluded.end() ||
                UnitTerrainLimit(world_, it->position, it->position, radius) < 1.f)
                continue;
            if (Distance(from, it->position) <= .5f)
                return {from, 0.f, false};
            const auto route = GroundPost(from, radius, it->position);
            if (route.distance != NoRoute)
                return route;
        }
        return {};
    }

    DeckDestination GroundPost(Vec3 from, float radius, Vec3 point) const {
        const std::pair goal{point, DeckDestination{point, 0.f, false}};
        return GroundRoute(from, radius, std::span(&goal, 1));
    }

    DeckDestination YardTarget(Vec3 from, float radius, bool outer, std::span<const Vec3> excluded = {}) const {
        std::vector<std::pair<Vec3, DeckDestination>> goals;
        for (const auto *enemy : outer ? outer_yard_ : courtyard_) {
            const auto point = YardPoint(*enemy);
            // Prefer a deeper objective when the available routes have similar lengths.
            const float penalty = .12f * (100.f - SiegeGroundScore(fort_, courts_, point));
            goals.emplace_back(point, DeckDestination{point, penalty, false});
        }
        if (goals.empty())
            return OccupyCourt(from, radius, outer, excluded);
        return GroundRoute(from, radius, goals, excluded);
    }

    DeckDestination YardRally(Vec3 from, float radius, const RegimentState &regiment,
                              size_t file, bool outer) const {
        // Re-form the files on the inside, leaving the gate and stairs clear.
        const auto gate = MarchFortressGatehouse(fort_);
        const auto columns = std::clamp<size_t>(regiment.formation.columns, 1, 5);
        const float spacing = std::max(regiment.formation.spacing_m, 2.f * radius + .05f);
        const Vec3 rally{outer ? gate.min_x - 4.f * spacing : gate.max_x + 4.f * spacing,
                         .5f * (gate.min_y + gate.max_y), fort_.center.z};
        const Vec3 place = rally + Vec3{-float(file / columns) * spacing,
            (float(file % columns) - .5f * float(columns - 1)) * spacing, 0.f};
        return GroundPost(from, radius, place);
    }

    DeckDestination GroundRoute(Vec3 from, float radius,
                                std::span<const std::pair<Vec3, DeckDestination>> goals,
                                std::span<const Vec3> excluded = {}) const {
        DeckDestination best;
        std::vector<std::pair<Vec3, float>> blocked;
        const auto clear = [&](Vec3 a, Vec3 b) { return UnitTerrainLimit(world_, a, b, radius) >= 1.f; };
        const auto consider = [&](Vec3 point, DeckDestination onward) {
            const float distance = Distance(from, point);
            if (distance + onward.distance >= best.distance)
                return;
            if (distance <= EndpointTolerance && onward.climbing) {
                best = onward;
                best.ground_anchor = point;
            } else if (clear(from, point)) {
                best = {point, distance + onward.distance, false};
                best.ground_anchor = point;
            } else {
                blocked.emplace_back(point, onward.distance);
            }
        };
        for (const auto &[point, onward] : goals)
            if (std::ranges::find(excluded, point) == excluded.end())
                consider(point, onward);

        std::erase_if(blocked, [&](const auto &goal) {
            return Distance(from, goal.first) + goal.second >= best.distance;
        });
        if (blocked.empty())
            return best;

        // Route around movement barriers using corners with clearance for the whole body.
        std::vector<Vec3> corners;
        std::vector<DeckDestination> approach;
        const float margin = radius + .035f;
        const bool in_ward = InDaykanOuterCurtain(fort_, from, -fort_.wall_half_thickness) &&
            !InFortressCourtyard(fort_, from);
        for (const auto &box : world_.scenario.obstacles) {
            if (!TerrainBlocksMovement(box))
                continue;
            for (float x : {box.min_x - margin, box.max_x + margin}) {
                for (float y : {box.min_y - margin, box.max_y + margin}) {
                    const Vec3 point{x, y, fort_.center.z};
                    const bool inner = InFortressCourtyard(fort_, point);
                    if ((in_ward ? inner || !InDaykanOuterCurtain(fort_, point) : !inner) || !clear(point, point))
                        continue;
                    corners.push_back(point);
                    approach.push_back(clear(from, point) ? DeckDestination{point, Distance(from, point), false} :
                                                            DeckDestination{});
                }
            }
        }
        std::vector<bool> visited(corners.size());
        for (;;) {
            size_t nearest = corners.size();
            float distance = best.distance;
            for (size_t i = 0; i < corners.size(); ++i) {
                if (!visited[i] && approach[i].distance < distance) {
                    nearest = i;
                    distance = approach[i].distance;
                }
            }
            if (nearest == corners.size())
                break;
            visited[nearest] = true;
            const auto corner = corners[nearest];
            const auto first = approach[nearest].point;
            const bool at_first = Distance(from, first) <= EndpointTolerance;
            for (const auto &[goal, onward] : blocked) {
                const float total = distance + Distance(corner, goal) + onward;
                if (total < best.distance && clear(corner, goal)) {
                    best = {at_first ? goal : first, total, false};
                    best.ground_anchor = goal;
                    if (!at_first)
                        best.ground_onward = approach[nearest].ground_onward.value_or(goal);
                }
            }
            for (size_t i = 0; i < corners.size(); ++i) {
                const float total = distance + Distance(corner, corners[i]);
                if (!visited[i] && total < approach[i].distance && total < best.distance && clear(corner, corners[i])) {
                    approach[i] = {at_first ? corners[i] : first, total, false};
                    if (!at_first)
                        approach[i].ground_onward = approach[nearest].ground_onward.value_or(corners[i]);
                }
            }
        }
        return best;
    }

    DeckDestination Choose(Vec3 from, float radius, bool descend) const {
        if (!descend)
            return ChooseRoute(from, radius, nullptr);
        const auto &exits = Descents();
        const auto clear = ChooseRoute(from, radius, &exits.clear);
        return clear.distance != NoRoute ? clear : ChooseRoute(from, radius, &exits.available);
    }

    const DeckDescents &Descents() const {
        if (descents_)
            return *descents_;
        std::vector<bool> available(ends_.size()), clear(ends_.size());
        for (size_t i = 0; i < ends_.size(); ++i) {
            const auto foot = ends_[i];
            if (!OnGround(foot) || (!InFortressCourtyard(fort_, foot) && !InDaykanOuterCurtain(fort_, foot, .2f)) ||
                UnitTerrainLimit(world_, foot, foot, .25f) < 1.f)
                continue;
            available[i] = true;
            clear[i] = std::ranges::none_of(world_.units, [&](const UnitState &unit) {
                const auto offset = unit.pose.position - foot;
                return unit.alive && std::abs(offset.z) < .70f && Dot(offset, offset) < .70f * .70f;
            });
        }
        return descents_.emplace(DeckDescents{RouteToDeck({}, &clear), RouteToDeck({}, &available)});
    }

    DeckDestination ChooseRoute(Vec3 from, float radius, const std::vector<DeckDestination> *descent,
                                const DeckAdvance *ranked = nullptr, std::optional<size_t> blocked = {},
                                std::span<const UnitState *const> unavailable = {}) const {
        const auto &route = descent ? *descent : ranked ? ranked->route : Advance();
        DeckDestination best;
        float cost = NoRoute;
        if (route.empty())
            return best;
        const bool on_ground = OnGround(from);
        for (size_t i = 0; i < links_.size(); ++i) {
            const auto &link = links_[i];
            if (link.roof_lip) {
                if (const auto step = FollowRoofLadder(from, i, route))
                    return *step;
                continue;
            }
            // A save can occur between rungs. Continue along the same physical ladder.
            if (from.z <= link.lower.z || from.z >= link.upper.z)
                continue;
            const auto fraction = (from.z - link.lower.z) / (link.upper.z - link.lower.z);
            const float allowed = std::min(link.upper.z - from.z, from.z - link.lower.z) <= LadderLandingRise
                ? LadderLandingWidth : EndpointTolerance;
            if (Distance(from, link.lower + (link.upper - link.lower) * fraction) > allowed)
                continue;
            if (!link.connected)
                return {link.lower, Distance(from, link.lower), true};
            // Once inside a stair flight, stay on it even if the exit fills again.
            if (descent && OnGround(link.lower))
                return {link.lower, Distance(from, link.lower), true};
            // Either endpoint can lead toward a defender. Use the remaining route
            // cost to avoid turning the soldier around on every other rung.
            for (const size_t end : {2 * i, 2 * i + 1}) {
                const float distance = Distance(from, ends_[end]) + route[end].distance;
                if (distance < best.distance) {
                    best = {ends_[end], distance, true, route[end].point};
                    best.climb_entry = end ^ 1;
                }
            }
            return best;
        }
        if (!descent && !on_ground) {
            const auto consider = [&](Vec3 point, const UnitState *enemy = nullptr) {
                const float distance = Distance(from, point);
                if (distance < cost && SameDeck(from, point)) {
                    best = {point, distance, false};
                    best.enemy = enemy;
                    cost = distance;
                }
            };
            if (ranked)
                for (const auto point : ranked->posts)
                    consider(point);
            for (const auto *unit : ranked ? ranked->targets : garrison_)
                if (std::ranges::find(unavailable, unit) == unavailable.end())
                    consider(unit->pose.position, unit);
        }
        for (size_t i = 0; i < ends_.size(); ++i) {
            if (route[i].distance == NoRoute || on_ground != OnGround(ends_[i]) || blocked == i)
                continue;
            const auto distance = Distance(from, ends_[i]);
            const float pressure = ranked && distance > EndpointTolerance
                ? .75f * float(rampart_approach_[i]) : 0.f;
            const float candidate = distance + route[i].distance + pressure;
            if (candidate >= cost)
                continue;
            if (distance <= EndpointTolerance) {
                best = route[i];
                cost = candidate;
                if (best.climbing) {
                    if (!descent || !OnGround(links_[i / 2].lower))
                        best.departure = i;
                    if (links_[i / 2].roof_lip) {
                        best.point = (*links_[i / 2].roof_lip)[i % 2];
                        best.roof_climb = true;
                    }
                }
            } else if (on_ground ? UnitTerrainLimit(world_, from, ends_[i], radius) >= 1.f :
                                  SameDeck(from, ends_[i])) {
                best = {ends_[i], distance + route[i].distance, false};
                cost = candidate;
            }
        }
        return best;
    }

public:
    DeckDestination ChooseRampartPost(Vec3 from, float radius, Vec3 point) const {
        if (OnGround(from) || OnGround(point))
            return {};
        if (SameDeck(from, point))
            return {point, Distance(from, point), false};
        const auto advance = DeckAdvance{{}, RouteToDeck({}, nullptr, std::span(&point, 1)), {point}};
        auto goal = ChooseRoute(from, radius, nullptr, &advance);
        return OnGround(goal.point) ? DeckDestination{} : goal;
    }

    DeckDestination RecoverDamagedRampartLadder(Vec3 from) const {
        if (topology_->damaged_rampart_ladders.empty() || SameDeck(from, from))
            return {};
        for (const auto i : topology_->damaged_rampart_ladders) {
            const auto &link = links_[i];
            if (!OnClimb(link, from))
                continue;
            if (!link.roof_lip)
                return {link.upper, Distance(from, link.upper), true};
            std::vector<DeckDestination> route(ends_.size());
            route[2 * i + 1] = {link.upper, 0.f, false};
            if (const auto recovery = FollowRoofLadder(from, i, route, true))
                return *recovery;
        }
        return {};
    }

    DeckDestination ChooseRelief(const UnitState &unit, float radius, const FortressBodies &bodies,
                                 std::vector<LandingClaim> &claims) {
        if (!defense_posts_)
            BuildDefensePosts(bodies);
        const auto from = unit.pose.position;
        const auto home = unit.slot.position;
        // A locally assigned gatehouse sentry is already covering its objective.
        if (std::ranges::any_of(*defense_posts_, [&](const RampartDefensePost &post) {
                return post.roof && post.Contains(home);
            }))
            return {};
        const bool reserve = OnTowerRoof(home);
        std::vector<std::pair<float, RampartDefensePost *>> choices;
        for (auto &post : *defense_posts_) {
            const bool arrived = post.Contains(from);
            if ((!reserve && !post.threatened) ||
                post.occupants + post.incoming >= FortressGateGuardCount + size_t(arrived))
                continue;
            choices.emplace_back(Distance(from, post.center) - post.priority, &post);
        }
        std::ranges::stable_sort(choices, {}, [](const auto &choice) { return choice.first; });
        for (const auto &choice : choices) {
            auto *post = choice.second;
            const Vec3 *seat = nullptr;
            auto gap = NoRoute;
            for (const auto &point : post->seats) {
                const auto distance = Distance(from, point);
                if (distance < gap && OpenRampartSeat(unit, radius, point, bodies, claims)) {
                    seat = &point;
                    gap = distance;
                }
            }
            if (!seat)
                continue;
            // All seats have a deck path to the center. Share the route to that
            // approach until the figure can walk directly to its reserved seat.
            DeckDestination goal;
            if (SameDeck(from, *seat)) {
                goal = {*seat, gap, false};
            } else {
                const auto point = post->center;
                if (!post->approach)
                    post->approach = DeckAdvance{{}, RouteToDeck({}, nullptr, std::span(&point, 1)), {point}};
                goal = ChooseRoute(from, radius, nullptr, &*post->approach);
            }
            if (goal.distance == NoRoute || OnGround(goal.point))
                continue;
            claims.push_back({*seat, radius});
            if (!post->Contains(from))
                ++post->incoming;
            return goal;
        }
        return {};
    }

    void AppendPotentialDebug(bool ramparts, std::vector<SiegePotentialPoint> &points) const {
        if (!ramparts) {
            for (const auto *yard : {&courtyard_, &outer_yard_})
                for (const auto *enemy : *yard)
                    points.push_back({YardPoint(*enemy), SiegePotentialKind::Courtyard, 0.f});
            return;
        }

        constexpr std::array kinds{SiegePotentialKind::Gatehouse, SiegePotentialKind::BallistaTower,
            SiegePotentialKind::ArcherTower, SiegePotentialKind::WallArchers, SiegePotentialKind::DefendedWall};
        const auto tiers = RampartTargets();
        for (size_t rank = 0; rank < tiers.size(); ++rank) {
            for (const auto point : tiers[rank].posts)
                points.push_back({point, kinds[rank], float(rank + 1)});
            for (const auto *enemy : tiers[rank].targets)
                points.push_back({enemy->pose.position, kinds[rank], float(rank + 1)});
        }
        for (const auto &bay : bays_) {
            const auto center = BayCenter(bay);
            if (SameDeck(center, center) && std::ranges::none_of(garrison_, [&](const UnitState *enemy) {
                return bay.Contains(enemy->pose.position);
                }))
                points.push_back({center, SiegePotentialKind::EmptyWall, float(tiers.size() + 1)});
        }
    }

    DeckDestination ChooseRampart(const UnitState &unit, float radius, const FortressBodies &bodies,
                                   std::vector<LandingClaim> &claims) const {
        if (!rampart_)
            BuildRampartPotential();
        const auto from = unit.pose.position;
        // A landed file must be able to fight the guard controlling its exit.
        DeckDestination contact;
        for (const auto *enemy : bodies.Nearby(from, 1.35f)) {
            const auto point = enemy->pose.position;
            const auto gap = Distance(from, point);
            const float reach = std::min(1.35f, (unit.archer ? DaggerWeapon(unit).range : unit.weapon.range) +
                radius + bodies.Radius(*enemy));
            if (gap <= reach && std::pair{gap, enemy->id} <
                    std::pair{contact.distance, contact.enemy ? contact.enemy->id : UnitId{}} &&
                UnitTeam(world_, *enemy) == fort_.defending_team && std::abs(from.z - point.z) <= EndpointTolerance &&
                SameDeck(from, point)) {
                contact = {point, gap, false};
                contact.enemy = enemy;
            }
        }
        if (contact.enemy)
            return contact;
        const auto descent = Choose(from, radius, true);
        const bool at_deck = SameDeck(from, from);
        const auto near_gate = [&](const auto &entry) {
            if (!SiegeSegmentIntact(world_, entry.first))
                return false;
            const auto &roof = entry.second;
            if (!GateGuardSpace(roof) && std::ranges::none_of(garrison_, [&](const UnitState *enemy) {
                    return OnGatehouseRoof(roof, enemy->pose.position, .18f);
                }))
                return false;
            const auto &bounds = roof.bounds;
            const float approach = std::max(bounds.max_x - bounds.min_x, bounds.max_y - bounds.min_y);
            return SameDeck(from, roof.center) || std::ranges::any_of(links_, [&](const DeckLink &link) {
                return link.connected && SameDeck(link.upper, roof.center) &&
                    (OnClimb(link, from) || (Distance(from, link.lower) <= approach && SameDeck(from, link.lower)));
            });
        };
        for (size_t rank = 0; rank < rampart_->size(); ++rank) {
            const auto &tier = (*rampart_)[rank];
            if (tier.targets.empty() && tier.posts.empty())
                continue;
            // Capturing a neighboring gate takes precedence. A distant gate
            // should not turn a landing party away from an open ward entrance
            // or a fight on its own stretch of curtain.
            if (rank == 0 && (descent.distance != NoRoute || !garrison_.empty()) &&
                std::ranges::none_of(topology_->gates, near_gate))
                continue;
            std::vector<const UnitState *> unavailable;
            for (;;) {
                auto goal = ChooseRoute(from, radius, nullptr, &tier, {}, unavailable);
                if (goal.departure && ReserveClimb(bodies, unit, radius, goal).distance == NoRoute)
                    goal = ChooseRoute(from, radius, nullptr, &tier, goal.departure, unavailable);
                if (goal.distance == NoRoute ||
                    (rank != 0 && fort_.castle_town && at_deck && !goal.climbing &&
                     descent.distance != NoRoute && goal.distance > descent.distance))
                    break;
                if (goal.enemy) {
                    if (const auto open = SpreadDeckEngagement(unit, radius, goal, bodies, claims))
                        return *open;
                    unavailable.push_back(goal.enemy);
                    continue;
                }
                const auto gate = std::ranges::find(topology_->gates, goal.point,
                    [](const auto &entry) { return entry.second.center; });
                if (gate != topology_->gates.end() && SameDeck(from, goal.point)) {
                    // Gate occupation awards guard posts in arrival order.
                    // An unassigned arrival waits for that allocator on the roof.
                    return {from, 0.f, false};
                }
                if (!goal.climbing) {
                    const auto end = std::ranges::find(ends_, goal.point);
                    if (end != ends_.end())
                        ++rampart_approach_[end - ends_.begin()];
                }
                return goal;
            }
        }
        return {};
    }

    DeckDestination SpreadOnRampart(const UnitState &unit, float radius, const FortressBodies &bodies,
                                     std::vector<LandingClaim> &claims) const {
        const auto from = unit.pose.position;
        const auto start = ConnectingBay(from);
        if (!start)
            return {};
        const float spacing = std::max(.55f, 2.f * radius + .05f);
        const auto post_cost = [&](Vec3 point) {
            float cost = 0.f;
            const auto penalize = [&](Vec3 exit) {
                const float distance = Distance(exit, point);
                cost += 2.f * std::max(0.f, 3.f * spacing - distance);
            };
            for (const auto exit : ends_)
                if (!OnGround(exit))
                    penalize(exit);
            for (const auto &ladder : world_.siege_equipment) {
                if (ladder.kind != SiegeEquipmentKind::Ladder || ladder.phase != SiegeEquipmentPhase::Emplaced)
                    continue;
                auto top = ladder.pose.position + Forward(ladder.pose.yaw) * SiegeExteriorLadderRunM;
                top.z += fort_.walk_height;
                penalize(ladder.outer_landing.value_or(top));
            }
            for (const auto &tower : world_.siege_towers)
                if (tower.phase == SiegeTowerPhase::Deployed)
                    penalize(tower.landing);
            return cost;
        };
        DeckDestination best;
        float score = NoRoute;
        const auto consider = [&](size_t index) {
            const auto &bay = bays_[index];
            const auto &bounds = bay.bounds;
            const auto center = BayCenter(bay);
            const float width = bounds.max_x - bounds.min_x;
            const float depth = bounds.max_y - bounds.min_y;
            const auto axis = width >= depth ? Vec3{1.f, 0.f, 0.f} : Vec3{0.f, 1.f, 0.f};
            const Vec3 lateral{axis.y, axis.x, 0.f};
            const float half_width = .5f * std::min(width, depth) - radius;
            const float extent = .5f * std::max(width, depth) - radius;
            const auto seat = [&](Vec3 candidate) {
                for (float side : {0.f, -1.f, 1.f}) {
                    const float offset = .5f * spacing * side;
                    if (side && std::abs(offset) > half_width)
                        continue;
                    const auto point = candidate + lateral * offset;
                    const float gap = Distance(from, point);
                    const float cost = gap + post_cost(point);
                    if (cost < score && SameDeck(from, point) &&
                        OpenRampartSeat(unit, radius, point, bodies, claims)) {
                        score = cost;
                        best = {point, gap, false};
                    }
                }
            };
            // Keep each live file on its own piece of usable paving. Start with
            // the closest station on the bay and fill outwards as it crowds.
            const float nearest = spacing * std::round(Dot(from - center, axis) / spacing);
            const float first = std::clamp(nearest, -std::max(0.f, extent), std::max(0.f, extent));
            seat(center + axis * first);
            for (float offset = spacing; offset <= 2.f * extent; offset += spacing) {
                if (offset > score + Distance(from, center + axis * first))
                    break;
                if (first + offset <= extent)
                    seat(center + axis * (first + offset));
                if (first - offset >= -extent)
                    seat(center + axis * (first - offset));
            }
        };
        consider(*start);
        for (const auto index : topology_->adjacent_bays[*start])
            consider(index);
        if (best.distance != NoRoute)
            claims.push_back({best.point, radius});
        return best;
    }

    bool OnGround(Vec3 point) const { return point.z <= fort_.center.z; }

    bool SameDeck(Vec3 a, Vec3 b) const {
        return ShareFortressDeck(world_, a, b);
    }

    DeckDestination ReserveClimb(const FortressBodies &bodies, const UnitState &unit, float radius,
                                 DeckDestination goal) const {
        const auto entry = goal.departure ? goal.departure : goal.climb_entry;
        if (entry && !OnGround(links_[*entry / 2].lower))
            return goal;
        if (!fort_.castle_town || !goal.climbing)
            return goal;
        const auto from = unit.pose.position;
        const auto landing = goal.departure ? ends_[*goal.departure ^ 1] : goal.point;
        if (OnGround(landing) || (!goal.departure && (goal.recover_old_climb ||
            std::abs(landing.z - from.z) > LadderLandingRise || !SameDeck(landing, landing))))
            return goal;

        struct Climber {
            const UnitState *unit;
            Vec3 exit;
            float radius;
            std::optional<Vec3> toward_tower;
        };
        std::vector<Climber> climbers;
        // Claims derive from the current figure's direction along its physical
        // flight. They never depend on which file next asks to start climbing.
        const float reach = topology_->longest_climb + 3.f * LadderLandingWidth + radius + bodies.MaxRadius();
        for (const auto *neighbor : bodies.Nearby(landing, reach)) {
            const auto &other = *neighbor;
            if (&other == &unit || !other.alive || other.pose.position.z <= fort_.center.z)
                continue;
            const auto point = other.pose.position;
            const float other_radius = bodies.Radius(other);
            const float nearby = 2.f * LadderLandingWidth + radius + other_radius;
            const auto flight = std::ranges::find_if(links_, [&](const DeckLink &link) {
                return link.connected && OnClimb(link, point);
            });
            if (flight == links_.end() || SameDeck(point, point))
                continue;
            const auto rise = flight->upper - flight->lower;
            const float direction = Dot(Forward(other.pose.yaw), rise);
            const bool going_up = std::abs(direction) > .05f ? direction > 0.f : !other.fortress_descending;
            const auto exit = going_up ? flight->upper : flight->lower;
            const auto precedence = std::pair{Distance(point, exit), other.id};
            const auto own_precedence = std::pair{Distance(from, landing), unit.id};
            if (Distance(exit, landing) < nearby && (goal.departure || precedence < own_precedence)) {
                const auto toward_tower = flight->roof_lip && !going_up ?
                    std::optional{flight->roof_lip->front() - flight->lower} : std::nullopt;
                climbers.push_back({&other, exit, other_radius, toward_tower});
            }
        }
        std::ranges::sort(climbers, {}, [](const Climber &climber) {
            return std::pair{Distance(climber.unit->pose.position, climber.exit), climber.unit->id};
        });
        std::vector<LandingClaim> claims;
        for (const auto &climber : climbers) {
            const auto seat = ClearDeckLanding(world_, bodies, *climber.unit, climber.radius, climber.exit, {},
                                              climber.toward_tower, claims);
            if (seat)
                claims.push_back({*seat, climber.radius});
            else if (goal.departure)
                return {};
        }
        auto toward_tower = goal.toward_tower;
        if (goal.departure) {
            const auto &link = links_[*goal.departure / 2];
            if (link.roof_lip && *goal.departure % 2 == 1)
                toward_tower = link.roof_lip->front() - link.lower;
        }
        if (const auto slot = ClearDeckLanding(world_, bodies, unit, radius, landing, goal.onward,
                                               toward_tower, claims)) {
            if (!goal.departure) {
                goal.point = *slot;
                goal.reserved_landing = true;
            }
            return goal;
        }
        return {};
    }

    bool MoveClimb(World &, FortressBodies &, UnitState &, DeckDestination, float radius, float dt,
                   const LocalMelee *) const;

private:
    bool CanAimAt(const UnitState &shooter, const UnitState &enemy, FireDiscipline discipline,
                  const LocalMelee *contact) const {
        const auto from = shooter.pose.position;
        const auto point = enemy.pose.position;
        return ProjectileDistance(from, point) < ProjectileRange(world_, shooter, point, discipline) &&
            (!contact || contact->RangedTargetAllowed(enemy, shooter.skirmisher)) &&
            !EvaluateTerrainShot(from, point, world_.scenario.obstacles).blocked &&
            FortressAllowsShot(world_, from, point) &&
            !MagicBlocksShot(world_, from, point) &&
            (!world_.scenario.hill || HillHasLineOfSight(*world_.scenario.hill, from, point));
    }

    void BuildDefensePosts(const FortressBodies &bodies) {
        auto &posts = defense_posts_.emplace();
        if (attackers_.empty())
            return;
        const float scale = fort_.wall_half_thickness / .8f;
        const auto ground = SiegeDefenseObjectives(world_);
        const auto append = [&](RampartDefensePost post) {
            if (post.seats.empty())
                return;
            post.occupants = DefensePostOccupants(world_, bodies, post);
            posts.push_back(std::move(post));
        };
        for (const auto &[id, roof] : topology_->gates) {
            if (!SiegeSegmentIntact(world_, id))
                continue;
            const auto threshold = Vec3{roof.center.x, roof.center.y, fort_.center.z};
            float priority = 0.f;
            const float shoulder_reach = GateShoulderReach(scale);
            for (const auto &goal : ground)
                if (goal.kind == SiegePotentialKind::Gatehouse && Distance(goal.position, threshold) <= shoulder_reach)
                    priority = std::max(priority, goal.value);
            const auto full_hits = world_.scenario.siege_segments[id - 1].kind == SiegeSegmentKind::Gate ?
                SiegeGateHits : SiegeWallHits;
            const bool threatened = world_.siege_segments[id - 1].remaining_hits < full_hits ||
                std::ranges::any_of(attackers_, [&](const UnitState *enemy) {
                    const auto point = enemy->pose.position;
                    return OnGatehouseRoof(roof, point, .12f) || Distance(point, threshold) <= 13.f * scale;
                });
            append(GateDefensePost(world_, id, roof, priority + (threatened ? 24.f : 0.f), threatened));
        }
        const auto crossing = [&](Vec3 landing, float yaw, float priority) {
            if (!SameDeck(landing, landing))
                return;
            auto post = RampartDefensePost{landing, {}, {}, priority, true};
            for (float lateral : {-2.15f, -1.15f, 1.15f, 2.15f}) {
                const auto point = landing + Right(yaw) * (lateral * scale);
                if (SameDeck(landing, point))
                    post.seats.push_back(point);
            }
            append(std::move(post));
        };
        for (const auto &ladder : world_.siege_equipment) {
            if (ladder.kind != SiegeEquipmentKind::Ladder || ladder.phase != SiegeEquipmentPhase::Emplaced)
                continue;
            auto landing = ladder.pose.position + Forward(ladder.pose.yaw) * SiegeExteriorLadderRunM;
            landing.z = fort_.center.z + fort_.walk_height;
            crossing(ladder.outer_landing.value_or(landing), ladder.pose.yaw, 96.f);
        }
        for (const auto &tower : world_.siege_towers)
            if (tower.phase == SiegeTowerPhase::Deployed && tower.remaining_hits)
                crossing(tower.landing, tower.pose.yaw, 98.f);
    }

    bool OpenRampartSeat(const UnitState &unit, float radius, Vec3 point, const FortressBodies &bodies,
                         std::span<const LandingClaim> claims) const {
        return !bodies.Occupied(unit, point, .02f) &&
            std::ranges::none_of(claims, [&](const LandingClaim &claim) {
                return Distance(point, claim.point) < radius + claim.radius + .02f;
            });
    }

    std::optional<DeckDestination> SpreadDeckEngagement(const UnitState &unit, float radius, DeckDestination goal,
                                                         const FortressBodies &bodies,
                                                         std::vector<LandingClaim> &claims) const {
        const auto from = unit.pose.position;
        const auto target = goal.point;
        const auto delta = target - from;
        const float gap = Length(delta);
        if (gap <= .002f)
            return goal;
        const Vec3 forward = delta * (1.f / gap);
        const Vec3 lateral{-forward.y, forward.x, 0.f};
        const auto *enemy = goal.enemy;
        const float reach = (unit.archer ? DaggerWeapon(unit).range : unit.weapon.range) +
            radius + bodies.Radius(*enemy);
        const float depth = std::max(.65f * reach, radius + bodies.Radius(*enemy) + .03f);
        const float spacing = std::max(.55f, 2.f * radius + .05f);
        for (float row : {depth, depth + spacing}) {
            for (const float side : {0.f, 1.f, -1.f}) {
                auto point = target - forward * row + lateral * (side * spacing);
                point.z = from.z;
                if (!SameDeck(from, point) || !SameDeck(point, target) ||
                    !OpenRampartSeat(unit, radius, point, bodies, claims))
                    continue;
                claims.push_back({point, radius});
                return DeckDestination{point, Distance(from, point), false};
            }
        }
        return {};
    }

    bool OnTowerRoof(Vec3 point) const {
        point.z -= fort_.center.z;
        if (std::abs(point.z - MarchFortressTowerWalkHeight(fort_)) <= .18f) {
            const float half = MarchFortressTowerHalfWidth(fort_);
            for (const auto center : MarchFortressTowers(fort_))
                if (std::abs(center.x - point.x) <= half && std::abs(center.y - point.y) <= half)
                    return true;
        }
        const float scale = fort_.wall_half_thickness / .8f;
        for (const auto &deck : MarchAuxiliaryFortressDecks(fort_)) {
            using Kind = MarchFortressDeckKind;
            if (deck.kind != Kind::SquareTower && deck.kind != Kind::RoundTower && deck.kind != Kind::Keep)
                continue;
            const Vec3 offset = point - deck.center * scale;
            if (std::abs(offset.z) > .18f)
                continue;
            if (deck.kind == Kind::RoundTower ? std::hypot(offset.x, offset.y) <= deck.half_extent.x * scale :
                std::abs(offset.x) <= deck.half_extent.x * scale && std::abs(offset.y) <= deck.half_extent.y * scale)
                return true;
        }
        return false;
    }

    std::array<DeckAdvance, 5> RampartTargets() const {
        std::array<DeckAdvance, 5> tiers;
        auto &[gatehouses, ballista_towers, bow_towers, wall_bows, defended_walls] = tiers;
        for (const auto &[id, roof] : topology_->gates) {
            if (SiegeSegmentIntact(world_, id) && GateGuardSpace(roof) &&
                std::ranges::none_of(garrison_, [&](const UnitState *enemy) {
                    return OnGatehouseRoof(roof, enemy->pose.position, .18f);
                }))
                gatehouses.posts.push_back(roof.center);
        }
        for (const auto *enemy : garrison_) {
            const auto point = enemy->pose.position;
            const bool gate = std::ranges::any_of(topology_->gates, [&](const auto &entry) {
                return SiegeSegmentIntact(world_, entry.first) && OnGatehouseRoof(entry.second, point, .18f);
            });
            const bool tower = OnTowerRoof(point);
            const bool bow = enemy->archer && enemy->platform == BattlePlatform::None &&
                HasProjectileAmmunition(world_, *enemy);
            auto &tier = gate ? gatehouses : tower && enemy->platform == BattlePlatform::Ballista ? ballista_towers :
                tower && bow ? bow_towers : bow ? wall_bows : defended_walls;
            tier.targets.push_back(enemy);
        }
        return tiers;
    }

    void BuildRampartPotential() const {
        for (auto &tier : rampart_.emplace(RampartTargets()))
            if (!tier.targets.empty() || !tier.posts.empty())
                tier.route = RouteToDeck(tier.targets, nullptr, tier.posts);
    }

    std::optional<DeckDestination> FollowRoofLadder(Vec3 from, size_t index,
                                                    const std::vector<DeckDestination> &route,
                                                    bool recover_to_roof = false) const {
        const auto &link = links_[index];
        const auto horizontal = [](Vec3 offset) { return std::hypot(offset.x, offset.y); };
        if (from.z < link.lower.z || from.z > link.roof_lip->front().z ||
            horizontal(from - link.lower) > horizontal(link.upper - link.lower) + LadderLandingWidth)
            return {};
        if ((std::abs(from.z - link.lower.z) <= EndpointTolerance && SameDeck(from, link.lower)) ||
            (std::abs(from.z - link.upper.z) <= EndpointTolerance && SameDeck(from, link.upper)))
            return {};

        const auto path = link.RoofPath();
        float error = NoRoute, climbed = 0.f, length = 0.f;
        size_t segment = 0;
        for (size_t i = 0; i + 1 < path.size(); ++i) {
            const auto leg = path[i + 1] - path[i];
            const float leg_length = battle::Length(leg);
            // An old saved point inside the tower below its roof cannot attach
            // to the inside landing from underneath the paving.
            if (i == path.size() - 2 && from.z < link.upper.z - EndpointTolerance) {
                length += leg_length;
                continue;
            }
            const float part = std::clamp(Dot(from - path[i], leg) / (leg_length * leg_length), 0.f, 1.f);
            const float offset = Distance(from, path[i] + leg * part);
            if (offset < error) {
                error = offset;
                segment = i;
                climbed = length + leg_length * part;
            }
            length += leg_length;
        }
        const float remaining = length - climbed;
        const float tolerance = std::min(climbed, remaining) <= LadderLandingRise ? LadderLandingWidth : EndpointTolerance;
        if (error > tolerance)
            return RecoverOldRoofClimb(from, link);

        const size_t lower = 2 * index, upper = lower + 1;
        const float descend = climbed + route[lower].distance;
        const float ascend = link.connected || recover_to_roof ? remaining + route[upper].distance : NoRoute;
        if (std::min(ascend, descend) >= NoRoute)
            return DeckDestination{};
        const bool go_up = ascend < descend;
        size_t next = go_up ? segment + 1 : segment;
        if (Distance(from, path[next]) <= EndpointTolerance) {
            if (go_up && next + 1 < path.size())
                ++next;
            else if (!go_up && next > 0)
                --next;
        }
        const auto onward = next == path.size() - 1 ? std::optional{route[upper].point} :
                            next == 0 ? std::optional{route[lower].point} : std::nullopt;
        DeckDestination destination{path[next], go_up ? ascend : descend, true, onward, true,
                                    next == 0 ? std::optional{path[1] - path[0]} : std::nullopt};
        if (link.connected)
            destination.climb_entry = go_up ? lower : upper;
        return destination;
    }

    std::optional<DeckDestination> RecoverOldRoofClimb(Vec3 from, const DeckLink &link) const {
        if (!link.connected || from.z <= link.lower.z || from.z >= link.upper.z)
            return {};
        const float scale = fort_.wall_half_thickness / .8f;
        const auto across = link.lower - link.upper;
        const Vec3 axis = Vec3{across.x, across.y, 0.f} * (1.f / std::hypot(across.x, across.y));
        // The previous Daykan route ran from 2.43 m to 1.15 m from the tower center.
        const Vec3 old_lower = link.lower - axis * (1.09f * scale);
        const Vec3 old_upper = link.upper - axis * (.57f * scale);
        const float height = (from.z - link.lower.z) / (link.upper.z - link.lower.z);
        if (Distance(from, old_lower + (old_upper - old_lower) * height) > .05f * scale)
            return {};
        const auto rail = link.roof_lip->front() - link.lower;
        const auto outside = link.lower + rail * ((from.z - link.lower.z) / rail.z);
        const auto offset = outside - from;
        const auto recovered = std::hypot(offset.x, offset.y) <= LegacyLadderRecoveryReachM ? outside : link.upper;
        return DeckDestination{recovered, Distance(from, recovered), true, {}, true, {}, true};
    }

    std::optional<size_t> ConnectingBay(Vec3 point) const {
        if (const auto bay = FortressWallBayAt(bays_, point))
            return bay;
        std::optional<size_t> nearest;
        float best = 2.5f;
        for (size_t i = 0; i < bays_.size(); ++i) {
            const auto &bay = bays_[i];
            if (std::abs(point.z - bay.height) > .18f)
                continue;
            const auto &bounds = bay.bounds;
            const Vec3 join{std::clamp(point.x, bounds.min_x, bounds.max_x),
                            std::clamp(point.y, bounds.min_y, bounds.max_y), bay.height};
            const float distance = Distance(point, join);
            if (distance < best && SameDeck(point, join)) {
                nearest = i;
                best = distance;
            }
        }
        return nearest;
    }

    bool GroundLadderHasSpace(Vec3 from, float radius, Vec3 foot) const {
        // Leave the next two places for files already heading onto this ladder.
        // A later arrival can take another ladder or approach the courtyard line.
        constexpr float NearbyLadderM = 22.f;
        const float gap = Distance(from, foot);
        if (gap > NearbyLadderM)
            return false;
        const float queue = std::max(1.3f, 4.f * radius);
        if (gap < queue)
            return true;
        unsigned waiting = 0;
        for (const auto &unit : world_.units)
            if (unit.alive && UnitTeam(world_, unit) != fort_.defending_team &&
                OnGround(unit.pose.position) && Distance(foot, unit.pose.position) < queue && ++waiting >= 2)
                return false;
        return true;
    }

    const std::vector<DeckDestination> &Advance() const {
        return advance_ ? *advance_ : advance_.emplace(RouteToDeck(garrison_));
    }

    std::vector<DeckDestination> RouteToDeck(std::span<const UnitState *const> targets,
                                             const std::vector<bool> *exits = nullptr,
                                             std::span<const Vec3> posts = {}) const {
        std::vector<Vec3> positions(posts.begin(), posts.end());
        positions.reserve(positions.size() + targets.size());
        for (const auto *unit : targets)
            positions.push_back(unit->pose.position);
        // Geometry is immutable. Target seeds are reusable only at the exact
        // same positions, in the same order. Exit availability is always live.
        auto &cache = topology_->reverse_routes;
        const bool cacheable = fort_.castle_town && !exits && positions.size() <= 256;
        if (cacheable) {
            const auto found = std::ranges::find(cache, positions, &DeckTopology::ReverseRoute::targets);
            if (found != cache.end())
                return found->route;
        }
        const auto count = ends_.size();
        std::vector<DeckDestination> route(count);
        for (size_t i = 0; i < count; ++i) {
            if (exits) {
                if ((*exits)[i])
                    route[i] = {ends_[i], 0.f, false};
                continue;
            }
            const auto consider = [&](Vec3 point) {
                const float distance = Distance(ends_[i], point);
                if (distance < route[i].distance && SameDeck(ends_[i], point))
                    route[i] = {point, distance, false};
            };
            for (const auto point : positions)
                consider(point);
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
                const float distance = route[nearest].distance + topology_->edges[nearest][i];
                if (distance < route[i].distance) {
                    const bool climb = i / 2 < links_.size() && nearest == (i ^ 1);
                    route[i] = {ends_[nearest], distance, climb,
                                climb ? std::optional{route[nearest].point} : std::nullopt};
                }
            }
        }
        if (cacheable) {
            constexpr size_t SavedRoutes = 8;
            if (cache.size() == SavedRoutes)
                cache.erase(cache.begin());
            cache.push_back({std::move(positions), route});
        }
        return route;
    }

    void ReadGateGuards(size_t gate, std::span<const UnitState *const> attackers, bool captured) {
        const auto &[id, roof] = topology_->gates[gate];
        const float tolerance = .12f * (fort_.wall_half_thickness / .8f);
        const auto posts = GatehouseGuardPosts(world_, id, roof);
        const bool holding = captured || !std::ranges::any_of(garrison_, [&](const UnitState *unit) {
            return OnGatehouseRoof(roof, unit->pose.position, tolerance);
        });
        size_t count = 0;
        std::array<bool, posts.size()> filled{};
        for (const auto *unit : attackers) {
            if (!OnGatehouseRoof(roof, unit->pose.position, tolerance))
                continue;
            const auto post = std::ranges::find(posts, unit->slot.position);
            if (post == posts.end() || filled[post - posts.begin()] || !CanOccupyGatehouse(world_, *unit))
                continue;
            // Keep a sentry in control of the door. The other guards are
            // needed on the neighboring curtain while defenders still hold it.
            const bool support_wall = captured && count && !garrison_.empty() &&
                ChooseRoute(unit->pose.position, 0.f, nullptr).distance != NoRoute;
            guards_.push_back({unit->id, *post, holding && !support_wall});
            filled[post - posts.begin()] = true;
            if (++count == FortressGateGuardCount)
                break;
        }
    }

    const World &world_;
    const MarchFortress &fort_;
    std::shared_ptr<const DeckTopology> topology_;
    const std::vector<DeckLink> &links_;
    const std::vector<Vec3> &ends_;
    std::vector<GateGuard> guards_;
    std::vector<const UnitState *> courtyard_, garrison_, outer_yard_, attackers_;
    const std::vector<SiegePotentialPoint> courts_;
    mutable std::optional<std::vector<DeckDestination>> advance_;
    mutable std::optional<DeckDescents> descents_;
    mutable std::optional<std::array<DeckAdvance, 5>> rampart_;
    std::optional<std::vector<RampartDefensePost>> defense_posts_;
    const std::vector<FortressWallBay> &bays_;
    mutable std::vector<unsigned> rampart_approach_;
};

float CourtyardBodyRadius(const RegimentState &regiment, const UnitState &unit, const LocalMelee *contact) {
    return contact ? contact->BodyRadius(unit) : regiment.formation.body_radius_m;
}

enum class CourtyardIntent { Attack, InnerYard, OuterYard };

class CourtyardPaths {
public:
    CourtyardPaths(const World &world, const DeckRoutes &routes, const FortressBodies &bodies,
                   std::vector<LandingClaim> &claims)
        : world_(world), routes_(routes), bodies_(bodies), claims_(claims) {}

    DeckDestination Choose(const UnitState &unit, float radius, CourtyardIntent intent,
                            const LocalMelee *contact) {
        const auto from = unit.pose.position;
        const auto exact = [&](std::span<const Vec3> excluded = {}) {
            return intent == CourtyardIntent::Attack ? routes_.ChooseGround(from, radius, nullptr, true, excluded) :
                routes_.YardTarget(from, radius, intent == CourtyardIntent::OuterYard, excluded);
        };
        const auto &fort = *world_.scenario.fortress;
        if (!fort.castle_town || !routes_.OnGround(from))
            return exact();
        const bool inner = InFortressCourtyard(fort, from);
        const bool outer = InDaykanOuterCurtain(fort, from, fort.wall_half_thickness);
        std::array<Vec3, AnchorLimit> excluded{};
        size_t blocked = 0;
        for (const auto &leg : legs_) {
            if (leg.intent != intent || leg.inner != inner || leg.outer != outer || leg.radius != radius ||
                Distance(from, leg.leader) > 8.f)
                continue;
            const auto &route = leg.route;
            // Return to the exact search at contact distance or when already
            // approaching the near side of a bend in this corridor.
            if (Distance(from, *route.ground_anchor) <= 2.5f || Distance(from, route.point) <= 1.f)
                return exact();
            if (const auto slot = ClearGroundSlot(leg, unit, radius, contact))
                return *slot;
            excluded[blocked++] = *route.ground_anchor;
        }

        auto route = exact(std::span(excluded).first(blocked));
        if (route.distance == NoRoute && blocked) {
            // Formation congestion at a staging slot shouldn't remove a
            // geometrically usable route for a figure already on its own line.
            return exact();
        }
        if (route.ground_anchor && !route.climbing && Distance(from, route.point) > 1.f &&
            Distance(from, *route.ground_anchor) > 2.5f && RoomForAnchor()) {
            legs_.push_back({from, route, radius, intent, inner, outer});
            claims_.push_back({route.point, radius});
        }
        return route;
    }

private:
    struct Leg {
        Vec3 leader;
        DeckDestination route;
        float radius;
        CourtyardIntent intent;
        bool inner, outer;
    };

    bool RoomForAnchor() const { return legs_.size() < AnchorLimit; }

    bool Claimed(Vec3 point, float radius) const {
        return std::ranges::any_of(claims_, [&](const LandingClaim &claim) {
            return Distance(point, claim.point) < radius + claim.radius;
        });
    }

    bool GroundOccupied(const UnitState &unit, const LocalMelee *contact, Vec3 slot, float radius) const {
        if (!contact)
            return bodies_.Occupied(unit, slot);
        const auto bodies = contact->GroundBodiesNear(slot, radius, unit.regiment);
        if (std::ranges::any_of(bodies, [&](const auto &body) {
                return Distance(slot, body.first) < radius + body.second;
            }))
            return true;
        const auto *own = FindRegiment(world_, unit.regiment);
        return own && std::ranges::any_of(own->units, [&](UnitId id) {
            const auto *other = FindUnit(world_, id);
            return other != &unit && other->alive &&
                Distance(slot, other->pose.position) < radius + contact->BodyRadius(*other);
        });
    }

    std::optional<DeckDestination> ClearGroundSlot(const Leg &leg, const UnitState &unit, float radius,
                                                    const LocalMelee *contact) {
        const auto from = unit.pose.position;
        const auto &route = leg.route;
        const auto forward = (route.point - leg.leader) * (1.f / Distance(route.point, leg.leader));
        const Vec3 lateral{-forward.y, forward.x, 0.f};
        const float spacing = std::max(.55f, 2.f * radius + .05f);
        const bool corner = route.ground_onward.has_value();
        const auto staging = corner ? route.point : route.point - forward * spacing;
        const auto next = route.ground_onward.value_or(*route.ground_anchor);
        const float side = Dot(from - leg.leader, lateral) < 0.f ? -1.f : 1.f;
        for (float lane : {side, -side, 2.f * side, -2.f * side, 0.f}) {
            const auto slot = staging + lateral * (lane * spacing);
            if (Dot(slot - from, forward) <= .15f || Claimed(slot, radius) ||
                UnitTerrainLimit(world_, from, slot, radius) < 1.f ||
                UnitTerrainLimit(world_, slot, next, radius) < 1.f || GroundOccupied(unit, contact, slot, radius))
                continue;
            claims_.push_back({slot, radius});
            return DeckDestination{slot, Distance(from, slot), false};
        }
        return {};
    }

    static constexpr size_t AnchorLimit = 6;
    const World &world_;
    const DeckRoutes &routes_;
    const FortressBodies &bodies_;
    std::vector<LandingClaim> &claims_;
    std::vector<Leg> legs_;
};

void MoveCourtyardFile(World &world, FortressBodies &bodies, UnitState &unit, DeckDestination goal,
                       float radius, float dt, const LocalMelee *contact) {
    const auto from = unit.pose.position;
    const float ground = world.scenario.fortress->center.z;
    if (!goal.climbing && from.z > ground && unit.speed > 0.f &&
        bodies.Occupied(unit, from, -.001f)) {
        // Older saves can have several files occupying the same point. Open
        // space at the current level before choosing a new line of attack.
        const float spacing = std::max(.55f, radius * 2.f + .02f);
        const float start_yaw = float(unit.id.value % 8) * (Pi / 4.f);
        for (float distance : {spacing, 2.f * spacing}) {
            for (unsigned side = 0; side < 8; ++side) {
                const auto escape = from + Forward(start_yaw + float(side) * (Pi / 4.f)) * distance;
                if (ShareFortressDeck(world, from, escape) && !bodies.Occupied(unit, escape) &&
                    bodies.MoveLimit(unit, escape) >= .999f) {
                    bodies.Move(unit, from + (escape - from) * std::min(1.f, unit.speed * dt / distance));
                    return;
                }
            }
        }
    }
    if (goal.distance == NoRoute)
        return;
    if (goal.climbing && !goal.reserved_landing && goal.point.z > ground &&
        std::abs(goal.point.z - from.z) <= LadderLandingRise) {
        // Land on the side that leads to the next waypoint. The closest shoulder
        // can leave the file pinned behind the same body in a narrow tower passage.
        if (const auto landing = ClearDeckLanding(world, bodies, unit, radius, goal.point,
                                                  goal.onward, goal.toward_tower))
            goal.point = *landing;
    }
    if (!goal.climbing && from.z > ground && goal.enemy) {
        const auto &enemy = *goal.enemy;
        const auto offset = enemy.pose.position - from;
        const float gap = Length(offset);
        if (std::hypot(offset.x, offset.y) > .00001f)
            unit.pose.yaw = std::atan2(offset.y, offset.x);
        const float range = unit.archer ? DaggerWeapon(unit).range : unit.weapon.range;
        if (gap <= (contact ? contact->MeleeReach(unit, enemy, range) : range) &&
            (!contact || contact->CanStrike(unit, enemy, range)))
            return;
    }
    const auto delta = goal.point - from;
    const float gap = Length(delta);
    if (gap < .00001f)
        return;
    if (goal.recover_old_climb) {
        // Leave the obsolete embedded pose once. Future steps follow the live ladder.
        if (std::hypot(delta.x, delta.y) <= LegacyLadderRecoveryReachM && !bodies.Occupied(unit, goal.point))
            bodies.Move(unit, goal.point);
        return;
    }
    if (delta.x != 0.f || delta.y != 0.f)
        unit.pose.yaw = std::atan2(delta.y, delta.x);
    const bool finishing_climb = goal.climbing && std::abs(delta.z) <= .18f;
    if (contact && !goal.roof_climb && !finishing_climb && contact->HoldForWindup(unit))
        return;
    const float climb_step = world.scenario.fortress->walk_height * dt / (.05f * FortressAssaultClimbTicks);
    const float step = !goal.climbing ? unit.speed * dt : goal.roof_climb ? climb_step :
        std::abs(delta.z) > .0001f ? gap * climb_step / std::abs(delta.z) : gap;
    auto next = step >= gap - .0001f ? goal.point : from + delta * (step / gap);
    if (goal.climbing) {
        if (bodies.MoveLimit(unit, next) < .999f)
            return;
    } else if (from.z <= ground) {
        if (contact)
            next = contact->Constrain(unit, next, unit.speed, dt);
        next = from + (next - from) * UnitTerrainLimit(world, from, next, radius);
    } else {
        const auto along = delta * (1.f / gap);
        const auto lateral = Right(unit.pose.yaw);
        float progress = 0.f;
        Vec3 best = from;
        // Check the whole swept body against the latest poses, including files
        // that already moved this tick. Try both shoulders before stopping.
        for (const auto travel : {next - from, (along * .6f + lateral * .8f) * step,
                                  (along * .6f - lateral * .8f) * step}) {
            const auto destination = from + travel * bodies.MoveLimit(unit, from + travel);
            const float advance = Dot(destination - from, along);
            if (advance > progress + .00001f && ShareFortressDeck(world, from, destination)) {
                best = destination;
                progress = advance;
            }
            if (travel == next - from && destination == next && best == next)
                break;
        }
        if (best == from) {
            // At body contact even a diagonal can worsen the overlap. A
            // lateral step gives opposing files room to pass on a wide roof.
            for (float side : {1.f, -1.f}) {
                const auto shoulder = from + lateral * (side * step);
                if (bodies.MoveLimit(unit, shoulder) >= .999f && ShareFortressDeck(world, from, shoulder)) {
                    best = shoulder;
                    break;
                }
            }
        }
        next = best;
    }
    bodies.Move(unit, next);
    if (goal.climbing && next == goal.point && next.z > from.z)
        RecordWallAscent(world, unit);
}

bool ClimbMagicAllowsMovement(const World &world, const UnitState &unit) {
    return world.magic_effects.empty() || (!IsInTimeCorridor(world, unit.regiment) &&
        MagicMovementMultiplier(world, unit.regiment, unit.id) > 0.f &&
        MagicMovementMultiplier(world, unit.regiment) > 0.f);
}

bool CanRepositionClimbUnit(const World &world, const UnitState &unit) {
    const auto *owner = FindRegiment(world, unit.regiment);
    return unit.alive && unit.control == ControlMode::FormationControlled && unit.id != world.controlled &&
        unit.speed > 0.f && !unit.time_skiff && !unit.jump_started_tick && unit.platform == BattlePlatform::None &&
        unit.troop != UnitTroop::Mounted && EffectiveMonsterKind(unit) == MonsterKind::None &&
        !IsSiegeEquipmentCrew(world, unit.id) &&
        (!owner || (!FortressAssaultOrdersOverride(world, *owner) &&
            (!owner->order || !(owner->order->player_direct || owner->order->priority >= PlayerOrderPriority) ||
                (owner->order->expiry_tick && world.tick >= owner->order->expiry_tick)))) &&
        ClimbMagicAllowsMovement(world, unit) && unit.melee_threat_until <= world.tick && !unit.kneeling_fire_tick &&
        std::ranges::none_of(world.attacks, [&](const PendingAttack &attack) {
            return !attack.projectile && (attack.source == unit.id || attack.target == unit.id);
        });
}

bool ClimbSweepClear(const World &world, const FortressBodies &bodies, const UnitState &unit,
                     float radius, Vec3 from, Vec3 to) {
    const FormationFootprint footprint{2.f * radius, 2.f * radius};
    return bodies.MoveLimit(unit, from, to) >= .999f &&
        (world.magic_effects.empty() ||
         FireWallMovementLimit(world, {from, unit.pose.yaw}, {to, unit.pose.yaw}, footprint) >= 1.f);
}

struct LadderTravel {
    std::array<Vec3, 5> points{};
    size_t count{};

    LadderTravel(const DeckLink &link, bool up, Vec3 landing)
        : count(link.roof_lip ? 4 : 2) {
        if (link.roof_lip) {
            const auto rail = link.RoofPath();
            std::ranges::copy(rail, points.begin());
        } else {
            points[0] = link.lower;
            points[1] = link.upper;
        }
        if (!up)
            std::reverse(points.begin(), points.begin() + count);
        if (landing != points[count - 1]) {
            // Stay on the authored rail until the last short step onto a shoulder.
            const auto leg = points[count - 2] - points[count - 1];
            points[count - 1] = points[count - 1] + leg * std::min(.75f / Length(leg), .75f);
            points[count++] = landing;
        }
    }

    size_t Next(Vec3 from) const {
        size_t nearest = 1;
        float error = NoRoute;
        for (size_t i = 1; i < count; ++i) {
            const auto leg = points[i] - points[i - 1];
            const float length_squared = Dot(leg, leg);
            if (length_squared <= .000001f)
                continue;
            const float t = std::clamp(Dot(from - points[i - 1], leg) / length_squared, 0.f, 1.f);
            const float offset = Distance(from, points[i - 1] + leg * t);
            if (offset < error) {
                nearest = i;
                error = offset;
            }
        }
        if (nearest + 1 < count && Distance(from, points[nearest]) <= .001f)
            ++nearest;
        return nearest;
    }

    float Remaining(Vec3 from) const {
        const auto next = Next(from);
        const auto leg = points[next] - points[next - 1];
        const auto length = Length(leg);
        float remaining = length > 0.f ? length - std::clamp(Dot(from - points[next - 1], leg) / length,
                                                              0.f, length) : 0.f;
        for (size_t i = next + 1; i < count; ++i)
            remaining += Distance(points[i - 1], points[i]);
        return remaining;
    }
};

template<class Consider>
void ClimbLandingCandidates(Vec3 mouth, float radius, float width, Consider consider) {
    consider(mouth);
    const auto spacing = std::max(.52f, 2.f * radius + .035f);
    for (float distance : {std::min(spacing, width), width}) {
        for (unsigned i = 0; i < 8; ++i)
            consider(mouth + Forward(float(i) * (Pi / 4.f)) * distance);
        if (spacing >= width)
            break;
    }
}

bool ClimbLandingFree(const World &world, const FortressBodies &bodies, const UnitState &unit,
                      float radius, Vec3 mouth, Vec3 seat) {
    if (!ShareFortressDeck(world, mouth, seat) || bodies.Occupied(unit, seat))
        return false;
    if (world.scenario.rules.tactical_command)
        return !DeckLandingReserved(world, unit, mouth, seat, radius) &&
            !EquipmentLandingReserved(world, unit, mouth, seat, radius);
    return std::ranges::none_of(world.fortress_climbs, [&](const FortressClimb &other) {
            return other.unit != unit.id && other.landing &&
                Distance(*other.landing, seat) < radius + bodies.Radius(*FindUnit(world, other.unit));
        });
}

std::optional<Vec3> FindClimbLanding(const World &world, const FortressBodies &bodies, const UnitState &unit,
                                      float radius, const DeckLink &link, bool up, std::optional<Vec3> onward) {
    const auto mouth = up ? link.upper : link.lower;
    const auto can_disperse = [&](Vec3 seat) {
        if (!world.scenario.rules.tactical_command)
            return true;
        for (unsigned i = 0; i < 8; ++i) {
            const auto step = seat + Forward(float(i) * (Pi / 4.f)) * PassageExitStep(radius);
            if (ShareFortressDeck(world, seat, step) && ClimbSweepClear(world, bodies, unit, radius, seat, step) &&
                !DeckLandingReserved(world, unit, seat, step, radius) &&
                !EquipmentLandingReserved(world, unit, seat, step, radius))
                return true;
        }
        // The first figure can establish a foothold beside an enemy controlling the lip.
        return std::ranges::any_of(bodies.Nearby(seat, 1.35f), [&](const UnitState *enemy) {
            return UnitTeam(world, *enemy) != UnitTeam(world, unit) &&
                Distance(seat, enemy->pose.position) <= 1.35f &&
                ShareFortressDeck(world, seat, enemy->pose.position);
        });
    };
    std::optional<Vec3> best;
    float best_cost = NoRoute;
    ClimbLandingCandidates(mouth, radius, LadderLandingWidth, [&](Vec3 seat) {
        if (!up && link.roof_lip && Dot(seat - mouth, link.roof_lip->front() - mouth) > EndpointTolerance)
            return;
        const float cost = Distance(mouth, seat) + (onward ? Distance(seat, *onward) : 0.f);
        if (cost >= best_cost || !ClimbLandingFree(world, bodies, unit, radius, mouth, seat) || !can_disperse(seat))
            return;
        const LadderTravel rail(link, up, seat);
        if (ClimbSweepClear(world, bodies, unit, radius, rail.points[rail.count - 2], seat)) {
            best = seat;
            best_cost = cost;
        }
    });
    return best;
}

bool HoldOutsideClimbExit(const World &world, const FortressBodies &bodies, const UnitState &unit,
                          DeckDestination goal, std::span<const Vec3> endpoints) {
    if (goal.distance == NoRoute || goal.climbing || goal.enemy)
        return false;
    const auto from = unit.pose.position;
    const auto radius = bodies.Radius(unit);
    return std::ranges::any_of(world.fortress_climbs, [&](const FortressClimb &climb) {
        const auto mouth = endpoints[(climb.departure - 1) ^ 1];
        const float distance = Distance(mouth, from);
        const auto *traveller = FindUnit(world, climb.unit);
        const float clearance = radius + bodies.Radius(*traveller) + LadderLandingWidth;
        // Keep a yielding file from stepping straight back into the exit while
        // the climber is waiting or using it. Other deck movement stays available.
        return distance <= clearance + .35f && Distance(mouth, goal.point) < std::min(distance, clearance) &&
            UnitTeam(world, unit) == UnitTeam(world, *traveller) && ShareFortressDeck(world, mouth, from) &&
            ClimbMagicAllowsMovement(world, *traveller) && CanRepositionClimbUnit(world, unit);
    });
}

void ClearIdleClimbBlocker(World &world, FortressBodies &bodies, const UnitState &climber,
                          Vec3 mouth, float radius, float dt) {
    const UnitState *blocker = nullptr;
    auto nearest = std::pair{NoRoute, UnitId{}};
    for (const auto *other : bodies.Nearby(mouth, radius + bodies.MaxRadius() + LadderLandingWidth)) {
        const float distance = Distance(mouth, other->pose.position);
        if (other == &climber || distance > radius + bodies.Radius(*other) + LadderLandingWidth ||
            std::pair{distance, other->id} >= nearest || UnitTeam(world, *other) != UnitTeam(world, climber) ||
            !ShareFortressDeck(world, mouth, other->pose.position) || !CanRepositionClimbUnit(world, *other) ||
            Length(other->desired_velocity) > ClimbProgress ||
            std::ranges::find(world.fortress_climbs, other->id, &FortressClimb::unit) != world.fortress_climbs.end())
            continue;
        blocker = other;
        nearest = {distance, other->id};
    }
    if (!blocker)
        return;
    auto &unit = *FindUnit(world, blocker->id);
    const auto from = unit.pose.position;
    const auto body = bodies.Radius(unit);
    const float clearance = radius + body + LadderLandingWidth;
    float best_distance = NoRoute;
    Vec3 destination = from;
    ClimbLandingCandidates(mouth, body, clearance + .35f, [&](Vec3 seat) {
        const float travel = Distance(from, seat);
        if (travel < best_distance && Distance(seat, mouth) >= clearance &&
            ClimbLandingFree(world, bodies, unit, body, mouth, seat) &&
            ShareFortressDeck(world, from, seat) && ClimbSweepClear(world, bodies, unit, body, from, seat)) {
            destination = seat;
            best_distance = travel;
        }
    });
    if (best_distance != NoRoute)
        bodies.Move(unit, from + (destination - from) * std::min(1.f, unit.speed * dt / best_distance));
}

std::optional<Vec3> RecoverStalledClimber(const World &world, const FortressBodies &bodies, const UnitState &unit,
                                         float radius, const DeckLink &link, bool on_ladder) {
    const auto from = unit.pose.position;
    std::optional<Vec3> best;
    float best_distance = NoRoute;
    for (const bool up : {false, true}) {
        const auto mouth = up ? link.upper : link.lower;
        const bool same_deck = ShareFortressDeck(world, from, mouth);
        if (!on_ladder && !same_deck)
            continue;
        ClimbLandingCandidates(mouth, radius, 2.f * LadderLandingWidth, [&](Vec3 seat) {
            if ((!up && link.roof_lip && Dot(seat - mouth, link.roof_lip->front() - mouth) > EndpointTolerance) ||
                Distance(from, seat) <= ClimbProgress || !ClimbLandingFree(world, bodies, unit, radius, mouth, seat))
                return;
            float distance = 0.f;
            if (same_deck) {
                if (!ShareFortressDeck(world, from, seat) ||
                    !ClimbSweepClear(world, bodies, unit, radius, from, seat))
                    return;
                distance = Distance(from, seat);
            } else {
                // Follow the authored rungs and lip in either direction before
                // stepping onto the deck. A straight shortcut can cross masonry.
                const LadderTravel path(link, up, mouth);
                Vec3 previous = from;
                for (size_t i = path.Next(from); i < path.count; ++i) {
                    if (!ClimbSweepClear(world, bodies, unit, radius, previous, path.points[i]))
                        return;
                    distance += Distance(previous, path.points[i]);
                    previous = path.points[i];
                }
                if (!ClimbSweepClear(world, bodies, unit, radius, previous, seat))
                    return;
                distance += Distance(previous, seat);
            }
            if (distance < best_distance) {
                best_distance = distance;
                best = seat;
            }
        });
    }
    return best;
}

bool DeckRoutes::MoveClimb(World &world, FortressBodies &bodies, UnitState &unit, DeckDestination goal,
                           float radius, float dt, const LocalMelee *contact) const {
    auto &queue = world.fortress_climbs;
    auto found = std::ranges::lower_bound(queue, unit.id, {}, &FortressClimb::unit);
    const bool registered = found != queue.end() && found->unit == unit.id;
    const auto from = unit.pose.position;
    auto request = goal.departure ? goal.departure : goal.climb_entry;
    if (registered && found->underway) {
        const auto entry = size_t(found->departure - 1);
        const auto &old_link = links_[entry / 2];
        if (old_link.connected &&
            (OnClimb(old_link, from) || Distance(from, ends_[entry]) <= EndpointTolerance))
            request = entry;
    }
    if (!request || OnGround(links_[*request / 2].lower) || !links_[*request / 2].connected) {
        if (registered)
            queue.erase(found);
        return HoldOutsideClimbExit(world, bodies, unit, goal, ends_);
    }
    const auto entry = *request;
    const auto &link = links_[entry / 2];
    const bool up = entry % 2 == 0;
    const Vec3 mouth = ends_[entry ^ 1];
    const bool on_ladder = OnClimb(link, from) && !SameDeck(from, from);
    const auto tick = world.tick + 1;
    const FortressClimb starting{unit.id, uint32_t(entry + 1), tick, tick, tick, 0, from, on_ladder};
    if (!registered)
        found = queue.insert(found, starting);
    else if (found->departure != entry + 1)
        *found = starting;
    auto &climb = *found;
    climb.requested_tick = tick;

    bool blocked_flight = false;
    if (!climb.underway) {
        for (const auto *other : bodies.Nearby(from, link.Length() + LadderLandingWidth)) {
            if (other == &unit)
                continue;
            const auto queued = std::ranges::lower_bound(queue, other->id, {}, &FortressClimb::unit);
            if (queued != queue.end() && queued->unit == other->id && (queued->departure - 1) / 2 == entry / 2 &&
                tick - queued->requested_tick <= 1) {
                const bool moving = ClimbMagicAllowsMovement(world, *other);
                blocked_flight |= queued->underway && !moving;
                const auto prior = size_t(queued->departure - 1);
                const bool ahead = moving && std::pair{queued->queued_tick, queued->unit} <
                    std::pair{climb.queued_tick, climb.unit} &&
                    Distance(other->pose.position, ends_[prior]) <= EndpointTolerance &&
                    FindClimbLanding(world, bodies, *other, bodies.Radius(*other), link, prior % 2 == 0, {});
                if ((queued->underway && moving) || ahead) {
                    // This is a legitimate queue. The figure on the ladder has
                    // its own progress watch, including its first step off the lip.
                    climb.landing.reset();
                    climb.observed_tick = tick;
                    climb.sample = from;
                    climb.stalled_ticks = 0;
                    return true;
                }
            }
            blocked_flight |= OnClimb(link, other->pose.position) && !SameDeck(other->pose.position,
                other->pose.position);
        }
    }
    const bool mobile = ClimbMagicAllowsMovement(world, unit);
    const bool tactical = world.scenario.rules.tactical_command;
    if (tactical && (!mobile || (contact && contact->HoldForWindup(unit)))) {
        climb.observed_tick = tick;
        climb.sample = from;
        climb.stalled_ticks = 0;
        return true;
    }
    if (mobile && !blocked_flight) {
        if (!climb.landing || !ClimbLandingFree(world, bodies, unit, radius, mouth, *climb.landing))
            climb.landing = FindClimbLanding(world, bodies, unit, radius, link, up, goal.onward);
        if (!climb.landing)
            ClearIdleClimbBlocker(world, bodies, unit, mouth, radius, dt);
    }

    if (tick - climb.observed_tick >= ClimbWatchInterval) {
        climb.observed_tick = tick;
        float advance = Distance(from, climb.sample);
        if (tactical && climb.underway) {
            const LadderTravel path(link, up, climb.landing.value_or(mouth));
            advance = path.Remaining(climb.sample) - path.Remaining(from);
        }
        climb.stalled_ticks = advance < ClimbProgress
            ? std::min(ClimbRecoveryInterval, climb.stalled_ticks + ClimbWatchInterval) : 0;
        climb.sample = from;
        if (climb.stalled_ticks >= ClimbRecoveryInterval && CanRepositionClimbUnit(world, unit)) {
            if (const auto seat = RecoverStalledClimber(world, bodies, unit, radius, link, on_ladder)) {
                bodies.Move(unit, *seat);
                if (seat->z > from.z)
                    RecordWallAscent(world, unit);
                unit.contact_travel = {};
                unit.bypassing = false;
                queue.erase(found);
                return true;
            }
        }
    }
    if (!mobile || blocked_flight || !climb.landing)
        return true;
    const LadderTravel path(link, up, *climb.landing);
    const auto next = path.points[path.Next(from)];
    const FormationFootprint footprint{2.f * radius, 2.f * radius};
    if (world.magic_effects.empty() ||
        FireWallMovementLimit(world, {from, unit.pose.yaw}, {next, unit.pose.yaw}, footprint) >= 1.f) {
        DeckDestination step{next, Distance(from, next), true};
        step.roof_climb = link.roof_lip.has_value();
        step.reserved_landing = true;
        MoveCourtyardFile(world, bodies, unit, step, radius, dt, contact);
        if (Distance(unit.pose.position, *climb.landing) <= .001f)
            queue.erase(found);
        else
            climb.underway |= unit.pose.position != from;
    }
    return true;
}

void AdvanceDaykanWallGuards(World &world, const RegimentState &post, FortressBodies &bodies,
                            DeckRoutes &routes, std::vector<LandingClaim> &claims,
                            float dt, const LocalMelee *contact) {
    const auto &order = post.order;
    const bool player_hold = order && IsHolding(order->type) && order->status == OrderStatus::Completed &&
        (order->player_direct || order->priority >= PlayerOrderPriority) &&
        (!order->expiry_tick || world.tick < order->expiry_tick);
    if (post.flight_altitude != FlightAltitude::Ground || player_hold || FortressAssaultOrdersOverride(world, post))
        return;
    for (const auto id : post.units) {
        auto &unit = *FindUnit(world, id);
        if (!IsDaykanWallPost(world, unit, &post) || !unit.alive || unit.speed <= 0.f ||
            unit.control != ControlMode::FormationControlled || world.controlled == id || unit.time_skiff ||
            unit.troop == UnitTroop::Mounted || IsSiegeEquipmentCrew(world, id))
            continue;
        const auto from = unit.pose.position;
        const auto station = unit.slot.position;
        if (routes.OnGround(from))
            continue;
        const auto radius = CourtyardBodyRadius(post, unit, contact);
        const auto recovery = routes.RecoverDamagedRampartLadder(from);
        if (recovery.distance != NoRoute) {
            MoveCourtyardFile(world, bodies, unit, routes.ReserveClimb(bodies, unit, radius, recovery), radius, dt,
                              contact);
            continue;
        }
        if (routes.CoveringRampart(unit, post, bodies, contact))
            continue;
        const bool at_home = WithinDaykanWallPost(world, station, from);
        const UnitState *threat = nullptr;
        float nearest = NoRoute;
        for (const auto *enemy : bodies.Nearby(at_home ? station : from, DaykanWallGuardRadiusM)) {
            const auto point = enemy->pose.position;
            const auto distance = Distance(from, point);
            if ((distance < nearest || (distance == nearest && threat && enemy->id < threat->id)) &&
                point.z > world.scenario.fortress->center.z && IsSiegeAttacker(world, UnitTeam(world, *enemy)) &&
                (!at_home || WithinDaykanWallPost(world, station, point)) &&
                ShareFortressDeck(world, from, point)) {
                threat = enemy;
                nearest = distance;
            }
        }
        DeckDestination goal;
        if (threat) {
            goal = {threat->pose.position, nearest, false};
            goal.enemy = threat;
        } else {
            goal = routes.ChooseRelief(unit, radius, bodies, claims);
            if (goal.distance == NoRoute)
                goal = routes.ChooseRampartPost(from, radius, station);
            goal = routes.ReserveClimb(bodies, unit, radius, goal);
        }
        if (!routes.MoveClimb(world, bodies, unit, goal, radius, dt, contact))
            MoveCourtyardFile(world, bodies, unit, goal, radius, dt, contact);
        if (threat && at_home && unit.pose.position != from &&
            !WithinDaykanWallPost(world, station, unit.pose.position))
            bodies.Move(unit, from);
        if (!threat && unit.pose.position == station)
            unit.pose.yaw = unit.slot.yaw;
    }
}
} // namespace

bool CanReachDaykanReliefPost(const World &world, Vec3 home, Vec3 point) {
    const auto &fort = world.scenario.fortress;
    if (!fort || !fort->castle_town || home.z <= fort->center.z || point.z <= fort->center.z)
        return false;
    if (ShareFortressDeck(world, home, point))
        return true;
    const auto topology = GetDeckTopology(world);
    const auto count = topology->ends.size();
    std::vector<bool> home_components(count);
    for (size_t i = 0; i < count; ++i)
        if (topology->rampart_components[i] != count && ShareFortressDeck(world, home, topology->ends[i]))
            home_components[topology->rampart_components[i]] = true;
    for (size_t i = 0; i < count; ++i)
        if (topology->rampart_components[i] != count && home_components[topology->rampart_components[i]] &&
            ShareFortressDeck(world, point, topology->ends[i]))
            return true;
    for (size_t i = 0; i < topology->links.size(); ++i) {
        const auto &link = topology->links[i];
        const auto component = topology->rampart_components[2 * i];
        if (link.connected && component != count && home_components[component] && OnClimb(link, point))
            return true;
    }
    return false;
}

bool IsDaykanRampartPosition(const World &world, Vec3 point) {
    const auto &fort = world.scenario.fortress;
    return fort && fort->castle_town && point.z > fort->center.z &&
        (ShareFortressDeck(world, point, point) ||
            std::ranges::any_of(GetDeckTopology(world)->links, [&](const DeckLink &link) {
                return OnSurvivingRampartLadder(world, link, point);
            }));
}

void AppendDeckPotentialDebug(const World &world, bool ramparts, std::vector<SiegePotentialPoint> &points) {
    DeckRoutes(world).AppendPotentialDebug(ramparts, points);
}

bool FortressClimbIsClear(const World &world, const UnitState &unit, Vec3 lower, Vec3 upper, bool ascend) {
    const auto topology = GetDeckTopology(world);
    const auto link = std::ranges::find_if(topology->links, [&](const DeckLink &candidate) {
        return candidate.lower == lower && candidate.upper == upper;
    });
    if (link == topology->links.end() || !link->connected)
        return false;
    const FortressBodies bodies(world);
    const float radius = bodies.Radius(unit);
    const auto landing = ascend ? upper : lower;
    if (!ClimbLandingFree(world, bodies, unit, radius, landing, landing))
        return false;
    const auto index = size_t(link - topology->links.begin());
    if (std::ranges::any_of(world.fortress_climbs, [&](const FortressClimb &climb) {
            return climb.unit != unit.id && climb.underway && (climb.departure - 1) / 2 == index &&
                world.tick + 1 - climb.requested_tick <= 1;
        }))
        return false;
    for (const auto *other : bodies.Nearby(lower, link->Length() + LadderLandingWidth)) {
        if (other != &unit && OnClimb(*link, other->pose.position) &&
            !ShareFortressDeck(world, other->pose.position, other->pose.position))
            return false;
    }
    return true;
}

bool ValidateFortressClimbs(const World &world) {
    if (world.fortress_climbs.empty())
        return true;
    if (!world.scenario.fortress || world.siege_segments.empty())
        return false;
    const auto topology = GetDeckTopology(world);
    UnitId previous{};
    for (const auto &climb : world.fortress_climbs) {
        if (climb.unit <= previous || !FindUnit(world, climb.unit) || !climb.departure ||
            (climb.departure - 1) / 2 >= topology->links.size() || !climb.queued_tick ||
            climb.queued_tick > climb.observed_tick || climb.observed_tick > climb.requested_tick ||
            climb.requested_tick > world.tick + 1 || climb.stalled_ticks > ClimbRecoveryInterval ||
            climb.stalled_ticks % ClimbWatchInterval || !Finite(climb.sample))
            return false;
        const auto index = size_t(climb.departure - 1);
        const auto &link = topology->links[index / 2];
        const auto mouth = topology->ends[index ^ 1];
        if (link.lower.z <= world.scenario.fortress->center.z || (climb.landing &&
            (!Finite(*climb.landing) || climb.landing->z != mouth.z ||
             Distance(*climb.landing, mouth) > LadderLandingWidth + .001f)))
            return false;
        previous = climb.unit;
    }
    return true;
}

std::vector<SiegeClimbJam> SiegeClimbJamsDebug(const World &world) {
    std::vector<SiegeClimbJam> jams;
    if (world.fortress_climbs.empty())
        return jams;
    const auto topology = GetDeckTopology(world);
    for (const auto &climb : world.fortress_climbs) {
        const auto *unit = FindUnit(world, climb.unit);
        const auto index = size_t(climb.departure - 1);
        if (climb.stalled_ticks >= ClimbWatchInterval && unit && unit->alive &&
            topology->links[index / 2].connected)
            jams.push_back({climb.unit, unit->pose.position, topology->ends[index ^ 1],
                            climb.stalled_ticks, index % 2 == 0});
    }
    return jams;
}

std::vector<SiegeGateRoofManning> SiegeGateRoofManningDebug(const World &world) {
    const auto &fort = world.scenario.fortress;
    if (!fort || world.siege_segments.empty())
        return {};
    const auto topology = GetDeckTopology(world);
    const FortressBodies bodies(world);
    std::vector<SiegeGateRoofManning> manning;
    for (const auto &[id, roof] : topology->gates) {
        if (!SiegeSegmentIntact(world, id))
            continue;
        const auto post = GateDefensePost(world, id, roof, 0.f, false);
        if (post.seats.empty())
            continue;
        auto threshold = SiegeSegmentAimPoint(world, id);
        threshold.z = fort->center.z;
        manning.push_back({threshold, GateShoulderReach(fort->wall_half_thickness / .8f),
                            DefensePostOccupants(world, bodies, post), FortressGateGuardCount});
    }
    return manning;
}

void AdvanceIncomingCourtyardFiles(World &world, const RegimentState &regiment, std::span<const UnitId> files,
                                   float dt, const LocalMelee *contact) {
    if (files.empty())
        return;
    const DeckRoutes routes(world);
    FortressBodies bodies(world, contact);
    std::vector<LandingClaim> claims;
    CourtyardPaths paths(world, routes, bodies, claims);
    for (const auto id : files) {
        auto &unit = *FindUnit(world, id);
        const auto from = unit.pose.position;
        const float radius = CourtyardBodyRadius(regiment, unit, contact);
        auto goal = unit.archer ? routes.ChooseGround(from, radius) :
            paths.Choose(unit, radius, CourtyardIntent::Attack, contact);
        if (goal.distance == NoRoute)
            goal = {unit.slot.position, Distance(from, unit.slot.position), false};
        goal = routes.ReserveClimb(bodies, unit, radius, goal);
        MoveCourtyardFile(world, bodies, unit, goal, radius, dt, contact);
    }
}

// Deck files keep their own route while grounded members continue their regiment's orders.
std::vector<bool> AdvanceCourtyardAssault(World &world, float dt, const LocalMelee *contact) {
    if (!world.scenario.fortress || world.siege_segments.empty())
        return {};
    const auto controlled_circle = ControlledMagicCircleRegiment(world);
    std::vector<bool> moved(world.regiments.size());
    std::optional<DeckRoutes> routes;
    std::optional<FortressBodies> occupancy;
    const auto bodies = [&]() -> FortressBodies & {
        return occupancy ? *occupancy : occupancy.emplace(world, contact);
    };
    const float ground = world.scenario.fortress->center.z;
    const bool daykan = world.scenario.fortress->castle_town;
    std::vector<LandingClaim> courtyard_claims, rampart_claims, relief_claims;
    for (auto &regiment : world.regiments) {
        if (regiment.id == controlled_circle)
            continue;
        if (UsesFortressGateDefense(world, regiment)) {
            if (!routes)
                routes.emplace(world);
            const auto post = *FortressGateDefensePost(world);
            const auto gate = world.scenario.siege_segments[FortressGateSegment(world) - 1].bounds;
            const auto lateral = Right(post.yaw);
            const auto face = Forward(post.yaw);
            const auto size = Vec3{gate.max_x - gate.min_x, gate.max_y - gate.min_y, 0.f};
            const auto radius = regiment.formation.body_radius_m;
            const float width = std::abs(Dot(size, lateral)) - 2.f * radius - .08f;
            const float spacing = std::max(regiment.formation.spacing_m, 2.f * radius + .08f);
            const auto available = unsigned(std::ranges::count_if(regiment.units, [&](UnitId id) {
                return CanGuardFortressGate(*FindUnit(world, id));
            }));
            const auto files = std::max(1u, std::min(available, unsigned(std::max(0.f, width) / spacing) + 1));
            const auto inner = post.position - face * (.5f * std::abs(Dot(size, face)) + radius + 1.f);
            unsigned file = 0;
            for (const auto id : regiment.units) {
                auto &unit = *FindUnit(world, id);
                if (!CanGuardFortressGate(unit) || !routes->OnGround(unit.pose.position))
                    continue;
                const unsigned index = file++;
                if (index >= 2 * files)
                    break;
                const auto offset = lateral * ((float(index % files) - .5f * float(files - 1)) * spacing);
                const auto position = post.position + offset - face * (index / files * spacing);
                const auto from = unit.pose.position;
                const auto body = CourtyardBodyRadius(regiment, unit, contact);
                const auto station = UnitTerrainLimit(world, from, position, body) >= 1.f ? position : inner + offset;
                unit.slot = {position, post.yaw};
                const auto goal = routes->GroundPost(from, body, station);
                MoveCourtyardFile(world, bodies(), unit, goal, body, dt, contact);
                unit.pose.yaw = post.yaw;
            }
            moved[&regiment - world.regiments.data()] = true;
            continue;
        }
        if (regiment.wall_detachment) {
            if (daykan && regiment.team == world.scenario.fortress->defending_team) {
                if (!routes)
                    routes.emplace(world);
                AdvanceDaykanWallGuards(world, regiment, bodies(), *routes, relief_claims, dt, contact);
            }
            continue;
        }
        if (!IsSiegeAttacker(world, regiment.team))
            continue;
        const bool inward_transit = IsInwardAssaultTransit(world, regiment);
        const bool autonomous = UsesCourtyardAssault(world, regiment);
        const auto *targeted = inward_transit ? nullptr : CourtyardAttackTarget(world, regiment);
        const bool overridden = FortressAssaultOrdersOverride(world, regiment);
        const auto *directed = overridden ? DirectedDeckOrder(world, regiment) : nullptr;
        std::optional<DeckRoutes> directed_routes;
        std::optional<CourtyardPaths> paths;
        const bool holding = overridden && !regiment.panic && !regiment.following_officer &&
            regiment.order && IsHolding(regiment.order->type);
        if (autonomous || targeted) {
            moved[&regiment - world.regiments.data()] = true;
            if (regiment.fortress_transit)
                regiment.fortress_transit->progress_tick = world.tick;
        }
        Vec3 center{};
        unsigned grounded = 0;
        size_t inner_file = 0, outer_file = 0;
        for (const auto id : regiment.units) {
            auto &unit = *FindUnit(world, id);
            const auto from = unit.pose.position;
            const bool on_ground = from.z <= ground;
            if (unit.fortress_descending && (on_ground || overridden || !unit.alive ||
                unit.control == ControlMode::PlayerControlled))
                unit.fortress_descending = false;
            const bool in_yard = on_ground && !overridden && ActsInsideFortressCourtyard(world, regiment, from);
            const bool in_outer_yard = on_ground && !in_yard && !overridden &&
                ActsInsideDaykanCurtain(world, regiment, from);
            if ((on_ground && !autonomous && !targeted && !in_yard && !in_outer_yard) ||
                !unit.alive || unit.control == ControlMode::PlayerControlled || unit.troop == UnitTroop::Mounted ||
                unit.platform != BattlePlatform::None || IsSiegeEquipmentCrew(world, id) ||
                HoldClearedGateBlocker(world, unit, regiment))
                continue;
            if (!routes)
                routes.emplace(world);
            const float radius = CourtyardBodyRadius(regiment, unit, contact);
            DeckDestination goal;
            bool keep_bow_post = false;
            const auto *guard = on_ground ? nullptr : routes->GateGuardPost(id);
            if (guard && guard->holding) {
                goal = {guard->point, Distance(from, guard->point), false};
                unit.fortress_descending = false;
            } else if (!on_ground) {
                if (directed) {
                    if (!directed_routes)
                        directed_routes.emplace(world, directed);
                    goal = directed_routes->Choose(from, radius, false);
                } else if (!overridden && !targeted && !unit.fortress_descending) {
                    goal = routes->ChooseRampart(unit, radius, bodies(), rampart_claims);
                }
                if (goal.distance == NoRoute && ((!directed && !holding) || !routes->SameDeck(from, from))) {
                    goal = routes->Choose(from, radius, true);
                    if (!overridden && !targeted && goal.distance != NoRoute)
                        unit.fortress_descending = true;
                }
                if (goal.distance == NoRoute && !overridden && !targeted)
                    goal = routes->SpreadOnRampart(unit, radius, bodies(), rampart_claims);
            } else if (in_yard || in_outer_yard) {
                auto &file = in_yard ? inner_file : outer_file;
                if (!paths)
                    paths.emplace(world, *routes, bodies(), courtyard_claims);
                goal = paths->Choose(unit, radius, in_yard ? CourtyardIntent::InnerYard : CourtyardIntent::OuterYard,
                                     contact);
                if (goal.distance == NoRoute)
                    goal = routes->YardRally(from, radius, regiment, file, in_outer_yard);
                ++file;
            } else if (targeted && (!unit.archer || regiment.order->type == OrderType::MeleeAssault))
                goal = routes->ChooseGround(from, radius, targeted);
            else if (autonomous && !unit.archer) {
                if (!paths)
                    paths.emplace(world, *routes, bodies(), courtyard_claims);
                goal = paths->Choose(unit, radius, CourtyardIntent::Attack, contact);
            } else if (autonomous && unit.archer) {
                const auto post = unit.slot.position;
                const auto discipline = regiment.fire_discipline;
                const auto *at_post = routes->BowTarget(unit, post, discipline, contact);
                const auto *in_range = at_post ? at_post : routes->BowTarget(unit, from, discipline, contact);
                if (at_post || discipline == FireDiscipline::Cease) {
                    // Finish clearing the gate lane if the assigned post supports fire.
                    goal = {post, Distance(from, post), false};
                    keep_bow_post = true;
                } else if (!in_range) {
                    goal = routes->ChooseGround(from, radius);
                }
                if (in_range) {
                    const auto aim = in_range->pose.position - from;
                    unit.pose.yaw = std::atan2(aim.y, aim.x);
                }
            }
            // Incoming transit files must first assemble in their reserved slots.
            if (autonomous && !unit.archer && on_ground && goal.distance == NoRoute)
                goal = routes->OccupyCourt(from, radius, false, {});
            if (!overridden && !targeted)
                goal = routes->ReserveClimb(bodies(), unit, radius, goal);
            if (!routes->MoveClimb(world, bodies(), unit, goal, radius, dt, contact))
                MoveCourtyardFile(world, bodies(), unit, goal, radius, dt, contact);
            if (unit.slot_index < regiment.slots.size()) {
                if (!keep_bow_post) {
                    unit.slot = guard ? Pose{guard->point, unit.pose.yaw} : unit.pose;
                    if (autonomous || targeted)
                        regiment.slots[unit.slot_index] = unit.slot;
                }
                if (unit.control == ControlMode::Returning)
                    unit.control = ControlMode::FormationControlled;
            }
            if (routes->OnGround(unit.pose.position)) {
                unit.fortress_descending = false;
                center = center + unit.pose.position;
                ++grounded;
            }
        }
        if ((autonomous || targeted) && grounded)
            regiment.pose.position = center * (1.f / grounded);
    }
    std::erase_if(world.fortress_climbs, [&](const FortressClimb &climb) {
        return climb.requested_tick != world.tick + 1;
    });
    return moved;
}
} // namespace battle
