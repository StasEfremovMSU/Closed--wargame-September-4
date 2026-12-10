#include "Fortress.h"
#include "LocalMelee.h"
#include "battle/Combat.h"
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
};

struct DeckAdvance {
    std::vector<const UnitState *> targets;
    std::vector<DeckDestination> route;
};

struct DeckDescents {
    std::vector<DeckDestination> clear, available;
};

class DeckRoutes {
public:
    explicit DeckRoutes(const World &world, const Order *ordered = nullptr)
        : world_(world), fort_(*world.scenario.fortress), bays_(FortressWallBays(world)),
          local_advance_(bays_.size()) {
        const auto append = [&](Vec3 lower, Vec3 upper, std::optional<std::array<Vec3, 2>> roof_lip = {}) {
            if (Distance(lower, upper) < EndpointTolerance)
                return;
            const bool connected = FortressDeckMeleePath(world_, upper, upper) &&
                (lower.z == fort_.center.z || FortressDeckMeleePath(world_, lower, lower));
            links_.push_back({lower, upper, connected, roof_lip});
            ends_.push_back(lower);
            ends_.push_back(upper);
        };
        for (size_t i = 0; i < fort_.ladder_feet.size(); ++i)
            append(fort_.ladder_feet[i], fort_.ladder_tops[i]);
        for (const auto &[lower, upper] : FortressGroundStairs(fort_))
            append(lower, upper);
        for (const auto &ladder : FortressRoofLadderPaths(fort_))
            append(ladder.lower, ladder.upper, ladder.roof_lip);
        if (!ordered) {
            for (uint32_t id = 1; id <= world.siege_segments.size(); ++id)
                if (SiegeSegmentIntact(world, id))
                    if (const auto roof = FortressGatehouseRoof(world, id))
                        gates_.push_back(roof->center);
        }
        // The gate court turns at each shoulder. A straight line from the
        // curtain to its roof ladder would cut across the air outside that walk.
        if (const auto court = ActivePalaepaphosCourt(fort_, world_.scenario.obstacles)) {
            const Vec3 walk{0.f, 0.f, fort_.walk_height};
            for (const auto [along, depth] : {std::pair{-7.5f, 0.f}, std::pair{-6.5f, 2.5f},
                                            std::pair{7.5f, 0.f}, std::pair{6.5f, -2.5f}})
                ends_.push_back(court->Point(along, depth) + walk);
        }

        for (const auto &unit : world.units) {
            if (!unit.alive || UnitTeam(world, unit) != fort_.defending_team)
                continue;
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
        const auto count = ends_.size();
        edges_.resize(count, std::vector<float>(count, NoRoute));
        for (size_t a = 0; a < count; ++a) {
            const bool ladder = a / 2 < links_.size();
            if (ladder && links_[a / 2].connected)
                edges_[a][a ^ 1] = links_[a / 2].Length();
            for (size_t b = a + 1; b < count; ++b) {
                if ((ladder && b == (a ^ 1)) || !SameDeck(ends_[a], ends_[b]))
                    continue;
                edges_[a][b] = edges_[b][a] = Distance(ends_[a], ends_[b]);
            }
        }
        advance_ = RouteToDeck(garrison_);
        if (!gates_.empty())
            capture_ = RouteToDeck({}, nullptr, true);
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
                if (gap >= nearest || gap >= ProjectileRange(world_, shooter, point, discipline) ||
                    (contact && !contact->RangedTargetAllowed(*enemy, unit.skirmisher)) ||
                    EvaluateTerrainShot(from, point, world_.scenario.obstacles).blocked ||
                    !FortressAllowsShot(world_, from, point) ||
                    (world_.scenario.hill && !HillHasLineOfSight(*world_.scenario.hill, from, point)))
                    continue;
                best = enemy;
                nearest = gap;
            }
        }
        return best;
    }

    DeckDestination ChooseGround(Vec3 from, float radius, const UnitState *ordered_target = nullptr,
                                 bool prefer_deck = false) const {
        if (ordered_target) {
            auto point = ordered_target->pose.position;
            point.z = fort_.center.z;
            return GroundPost(from, radius, point);
        }

        std::vector<std::pair<Vec3, DeckDestination>> goals;
        const auto append_ladders = [&](bool need_space_nearby) {
            for (size_t i = 0; i < ends_.size(); ++i)
                if (OnGround(ends_[i]) && advance_[i].distance != NoRoute &&
                    (!need_space_nearby || GroundLadderHasSpace(from, radius, ends_[i])))
                    goals.emplace_back(ends_[i], advance_[i]);
        };
        if (prefer_deck) {
            append_ladders(true);
            const auto deck = GroundRoute(from, radius, goals);
            if (deck.distance != NoRoute)
                return deck;
            goals.clear();
        }
        for (const auto *enemy : courtyard_) {
            auto point = enemy->pose.position;
            point.z = fort_.center.z;
            goals.emplace_back(point, DeckDestination{point, 0.f, false});
        }
        if (prefer_deck) {
            const auto court = GroundRoute(from, radius, goals);
            if (court.distance != NoRoute)
                return court;
            goals.clear();
        }
        // When the courtyard offers no fight, any reachable deck route is worth taking.
        append_ladders(false);
        return GroundRoute(from, radius, goals);
    }

    DeckDestination GroundPost(Vec3 from, float radius, Vec3 point) const {
        const std::pair goal{point, DeckDestination{point, 0.f, false}};
        return GroundRoute(from, radius, std::span(&goal, 1));
    }

    DeckDestination ChooseYard(Vec3 from, float radius, const RegimentState &regiment,
                               size_t file, bool outer) const {
        std::vector<std::pair<Vec3, DeckDestination>> goals;
        for (const auto *enemy : outer ? outer_yard_ : courtyard_) {
            auto point = enemy->pose.position;
            point.z = fort_.center.z;
            goals.emplace_back(point, DeckDestination{point, 0.f, false});
        }
        const auto target = GroundRoute(from, radius, goals);
        if (target.distance != NoRoute)
            return target;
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
                                std::span<const std::pair<Vec3, DeckDestination>> goals) const {
        DeckDestination best;
        std::vector<std::pair<Vec3, float>> blocked;
        const auto clear = [&](Vec3 a, Vec3 b) { return UnitTerrainLimit(world_, a, b, radius) >= 1.f; };
        const auto consider = [&](Vec3 point, DeckDestination onward) {
            const float distance = Distance(from, point);
            if (distance + onward.distance >= best.distance)
                return;
            if (distance <= EndpointTolerance && onward.climbing)
                best = onward;
            else if (clear(from, point))
                best = {point, distance + onward.distance, false};
            else
                blocked.emplace_back(point, onward.distance);
        };
        for (const auto &[point, onward] : goals)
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
        for (const auto &box : world_.scenario.obstacles) {
            if (!TerrainBlocksMovement(box))
                continue;
            for (float x : {box.min_x - margin, box.max_x + margin}) {
                for (float y : {box.min_y - margin, box.max_y + margin}) {
                    const Vec3 point{x, y, fort_.center.z};
                    if (!InFortressCourtyard(fort_, point) || !clear(point, point))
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
                if (total < best.distance && clear(corner, goal))
                    best = {at_first ? goal : first, total, false};
            }
            for (size_t i = 0; i < corners.size(); ++i) {
                const float total = distance + Distance(corner, corners[i]);
                if (!visited[i] && total < approach[i].distance && total < best.distance && clear(corner, corners[i]))
                    approach[i] = {at_first ? corners[i] : first, total, false};
            }
        }
        return best;
    }

    DeckDestination Choose(Vec3 from, float radius, bool descend, bool capture = false,
                           bool limit_contour = false) const {
        if (!descend)
            return ChooseRoute(from, radius, capture, limit_contour, nullptr);
        const auto &exits = Descents();
        const auto clear = ChooseRoute(from, radius, false, false, &exits.clear);
        return clear.distance != NoRoute ? clear : ChooseRoute(from, radius, false, false, &exits.available);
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

    DeckDestination ChooseRoute(Vec3 from, float radius, bool capture, bool limit_contour,
                                 const std::vector<DeckDestination> *descent) const {
        const auto *local = limit_contour ? LocalAdvance(from) : nullptr;
        const auto &route = descent ? *descent : capture ? capture_ : local ? local->route : advance_;
        DeckDestination best;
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
            const auto *upper = limit_contour ? LocalAdvance(link.upper) : nullptr;
            // Once inside a stair flight, stay on it even if the exit fills again.
            if ((descent || (upper && upper->targets.empty())) && OnGround(link.lower))
                return {link.lower, Distance(from, link.lower), true};
            const auto &on_ladder_route = upper ? upper->route : route;
            // Either endpoint can lead toward a defender. Use the remaining route
            // cost to avoid turning the soldier around on every other rung.
            for (const size_t end : {2 * i, 2 * i + 1}) {
                const float distance = Distance(from, ends_[end]) + on_ladder_route[end].distance;
                if (distance < best.distance)
                    best = {ends_[end], distance, true, on_ladder_route[end].point};
            }
            return best;
        }
        if (!descent && !on_ground) {
            const auto consider = [&](Vec3 point) {
                const float distance = Distance(from, point);
                if (distance < best.distance && SameDeck(from, point))
                    best = {point, distance, false};
            };
            if (capture) {
                for (const auto point : gates_)
                    consider(point);
            } else {
                for (const auto *unit : local ? local->targets : garrison_)
                    consider(unit->pose.position);
            }
        }
        for (size_t i = 0; i < ends_.size(); ++i) {
            if (route[i].distance == NoRoute || on_ground != OnGround(ends_[i]))
                continue;
            const auto distance = Distance(from, ends_[i]);
            if (distance + route[i].distance >= best.distance)
                continue;
            if (distance <= EndpointTolerance) {
                best = route[i];
                if (best.climbing && links_[i / 2].roof_lip) {
                    best.point = (*links_[i / 2].roof_lip)[i % 2];
                    best.roof_climb = true;
                }
            } else if (on_ground ? UnitTerrainLimit(world_, from, ends_[i], radius) >= 1.f :
                                  SameDeck(from, ends_[i])) {
                best = {ends_[i], distance + route[i].distance, false};
            }
        }
        return best;
    }

public:
    DeckDestination ChooseGate(Vec3 from, float radius, bool limit_contour) const {
        // A file already on a gate roof may hold it. Otherwise a local landing
        // party with distant defenders descends instead of crossing the ward on the wall.
        if ((!courtyard_.empty() || !outer_yard_.empty() || (limit_contour && !garrison_.empty())) &&
            !std::ranges::any_of(gates_, [&](Vec3 center) {
                return SameDeck(from, center);
            }))
            return {};
        return Choose(from, radius, false, true);
    }

    bool OnGround(Vec3 point) const { return point.z <= fort_.center.z; }

    bool SameDeck(Vec3 a, Vec3 b) const {
        return ShareFortressDeck(world_, a, b);
    }

private:
    std::optional<DeckDestination> FollowRoofLadder(Vec3 from, size_t index,
                                                    const std::vector<DeckDestination> &route) const {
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
        const float ascend = link.connected ? remaining + route[upper].distance : NoRoute;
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
        return DeckDestination{path[next], go_up ? ascend : descend, true, onward, true,
                               next == 0 ? std::optional{path[1] - path[0]} : std::nullopt};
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

    const DeckAdvance *LocalAdvance(Vec3 from) const {
        const auto start = ConnectingBay(from);
        if (!start)
            return nullptr;
        auto &cached = local_advance_[*start];
        if (cached)
            return &*cached;
        constexpr unsigned Reach = 5;
        std::vector<unsigned> hops(bays_.size(), Reach + 1);
        std::vector<size_t> frontier{*start};
        hops[*start] = 0;
        for (size_t i = 0; i < frontier.size() && hops[frontier[i]] < Reach; ++i) {
            const auto &current = bays_[frontier[i]];
            const auto &a = current.bounds;
            for (size_t j = 0; j < bays_.size(); ++j) {
                const auto &other = bays_[j];
                const auto &b = other.bounds;
                if (hops[j] <= Reach || std::abs(other.height - current.height) > .002f ||
                    a.min_x > b.max_x + .002f || b.min_x > a.max_x + .002f ||
                    a.min_y > b.max_y + .002f || b.min_y > a.max_y + .002f)
                    continue;
                hops[j] = hops[frontier[i]] + 1;
                frontier.push_back(j);
            }
        }
        auto &advance = cached.emplace();
        const auto near = [&](Vec3 point) {
            const auto bay = ConnectingBay(point);
            return bay && hops[*bay] <= Reach;
        };
        // A corner roof may have an entrance on each of two disconnected curtains.
        std::vector<Vec3> nearby_roofs;
        for (const auto &link : links_)
            if (link.connected && near(link.lower))
                nearby_roofs.push_back(link.upper);
        for (const auto *unit : garrison_) {
            const auto point = unit->pose.position;
            if (near(point) || std::ranges::any_of(nearby_roofs, [&](Vec3 landing) {
                    return SameDeck(point, landing);
                }))
                advance.targets.push_back(unit);
        }
        advance.route = RouteToDeck(advance.targets);
        return &advance;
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

    std::vector<DeckDestination> RouteToDeck(std::span<const UnitState *const> targets,
                                             const std::vector<bool> *exits = nullptr, bool capture = false) const {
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
            if (capture) {
                for (const auto point : gates_)
                    consider(point);
            } else {
                for (const auto *unit : targets)
                    consider(unit->pose.position);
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
                if (distance < route[i].distance) {
                    const bool climb = i / 2 < links_.size() && nearest == (i ^ 1);
                    route[i] = {ends_[nearest], distance, climb,
                                climb ? std::optional{route[nearest].point} : std::nullopt};
                }
            }
        }
        return route;
    }

    const World &world_;
    const MarchFortress &fort_;
    std::vector<DeckLink> links_;
    std::vector<Vec3> ends_, gates_;
    std::vector<const UnitState *> courtyard_, garrison_, outer_yard_;
    std::vector<std::vector<float>> edges_;
    std::vector<DeckDestination> advance_, capture_;
    mutable std::optional<DeckDescents> descents_;
    std::vector<FortressWallBay> bays_;
    mutable std::vector<std::optional<DeckAdvance>> local_advance_;
};

float CourtyardBodyRadius(const RegimentState &regiment, const UnitState &unit, const LocalMelee *contact) {
    return contact ? contact->BodyRadius(unit) : regiment.formation.body_radius_m;
}

void MoveCourtyardFile(World &world, UnitState &unit, DeckDestination goal,
                       float radius, float dt, const LocalMelee *contact) {
    const auto from = unit.pose.position;
    const float ground = world.scenario.fortress->center.z;
    const auto body_blocks = [&](Vec3 point, bool station) {
        return std::ranges::any_of(world.units, [&](const UnitState &other) {
            if (&other == &unit || !other.alive)
                return false;
            const auto occupied = other.pose.position;
            const float clearance = radius + (contact ? contact->BodyRadius(other) : radius);
            const float distance = Distance(point, occupied);
            return distance < clearance && (station || distance + .00001f < Distance(from, occupied));
        });
    };
    if (goal.climbing && goal.point.z > ground && std::abs(goal.point.z - from.z) <= LadderLandingRise &&
        body_blocks(goal.point, true)) {
        // Land on the side that leads to the next waypoint. The closest shoulder
        // can leave the file pinned behind the same body in a narrow tower passage.
        std::pair best{NoRoute, NoRoute};
        const auto landing = goal.point;
        const float spacing = std::max(.52f, 2.f * radius + .035f);
        for (const Vec3 axis : {Vec3{1.f, 0.f, 0.f}, Vec3{-1.f, 0.f, 0.f},
                                Vec3{0.f, 1.f, 0.f}, Vec3{0.f, -1.f, 0.f}}) {
            for (float lateral : {spacing, LadderLandingWidth}) {
                if (lateral > LadderLandingWidth)
                    continue;
                const auto shoulder = landing + axis * lateral;
                if (goal.toward_tower && Dot(shoulder - landing, *goal.toward_tower) > EndpointTolerance)
                    continue;
                const auto cost = std::pair{goal.onward ? Distance(shoulder, *goal.onward) : 0.f,
                                            Distance(from, shoulder)};
                if (cost < best && ShareFortressDeck(world, landing, shoulder) && !body_blocks(shoulder, true)) {
                    goal.point = shoulder;
                    best = cost;
                }
            }
        }
    }
    const auto delta = goal.point - from;
    const float gap = Length(delta);
    if (goal.distance == NoRoute || gap < .00001f)
        return;
    if (goal.recover_old_climb) {
        // Leave the obsolete embedded pose once. Future steps follow the live ladder.
        if (std::hypot(delta.x, delta.y) <= LegacyLadderRecoveryReachM && !body_blocks(goal.point, true))
            unit.pose.position = goal.point;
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
        if (body_blocks(next, false))
            return;
    } else {
        if (contact)
            next = contact->Constrain(unit, next, unit.speed, dt);
        if (from.z <= ground) {
            next = from + (next - from) * UnitTerrainLimit(world, from, next, radius);
        } else if (!ShareFortressDeck(world, from, next)) {
            return;
        } else if (Distance(next, from) < .00001f || body_blocks(next, false)) {
            // The navigation snapshot precedes this move. Keep the space claimed by files
            // already moved this tick and let a blocked file work around their shoulders.
            const auto across = Right(unit.pose.yaw) * step;
            for (float direction : {-1.f, 1.f}) {
                const auto shoulder = from + (next - from) * .45f + across * (.75f * direction);
                if (ShareFortressDeck(world, from, shoulder) && !body_blocks(shoulder, false)) {
                    unit.pose.position = shoulder;
                    return;
                }
            }
            return;
        }
    }
    unit.pose.position = next;
}

void AdvanceDaykanWallGuards(World &world, const RegimentState &post, std::span<const UnitState *const> intruders,
                            float dt, const LocalMelee *contact) {
    for (const auto id : post.units) {
        auto &unit = *FindUnit(world, id);
        if (!IsDaykanWallPost(world, unit, &post) || !unit.alive || unit.speed <= 0.f ||
            unit.control != ControlMode::FormationControlled || (unit.archer && HasProjectileAmmunition(world, unit)))
            continue;
        const auto from = unit.pose.position;
        const auto station = unit.slot.position;
        DeckDestination goal{station, Distance(from, station), false};
        const UnitState *threat = nullptr;
        float nearest = NoRoute;
        for (const auto *enemy : intruders) {
            const auto point = enemy->pose.position;
            const auto distance = Distance(from, point);
            if (distance < nearest && WithinDaykanWallPost(world, station, point) &&
                ShareFortressDeck(world, from, point)) {
                threat = enemy;
                nearest = distance;
            }
        }
        if (threat)
            goal = {threat->pose.position, nearest, false};
        MoveCourtyardFile(world, unit, goal, CourtyardBodyRadius(post, unit, contact), dt, contact);
        if (unit.pose.position != from && !WithinDaykanWallPost(world, station, unit.pose.position))
            unit.pose.position = from;
        if (!threat && unit.pose.position == station)
            unit.pose.yaw = unit.slot.yaw;
    }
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
        auto goal = routes.ChooseGround(from, radius, nullptr, !unit.archer);
        if (goal.distance == NoRoute)
            goal = {unit.slot.position, Distance(from, unit.slot.position), false};
        MoveCourtyardFile(world, unit, goal, radius, dt, contact);
    }
}

// Deck files keep their own route while grounded members continue their regiment's orders.
std::vector<bool> AdvanceCourtyardAssault(World &world, float dt, const LocalMelee *contact) {
    if (!world.scenario.fortress || world.siege_segments.empty())
        return {};
    const auto controlled_circle = ControlledMagicCircleRegiment(world);
    std::vector<bool> moved(world.regiments.size());
    std::optional<DeckRoutes> routes;
    const float ground = world.scenario.fortress->center.z;
    const bool daykan = world.scenario.fortress->castle_town;
    std::vector<const UnitState *> daykan_intruders;
    if (daykan)
        for (const auto &unit : world.units)
            if (unit.alive && unit.pose.position.z > ground && IsSiegeAttacker(world, UnitTeam(world, unit)))
                daykan_intruders.push_back(&unit);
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
                MoveCourtyardFile(world, unit, goal, body, dt, contact);
                unit.pose.yaw = post.yaw;
            }
            moved[&regiment - world.regiments.data()] = true;
            continue;
        }
        if (regiment.wall_detachment) {
            if (daykan)
                AdvanceDaykanWallGuards(world, regiment, daykan_intruders, dt, contact);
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
                unit.platform != BattlePlatform::None || IsSiegeEquipmentCrew(world, id))
                continue;
            if (!routes)
                routes.emplace(world);
            const float radius = CourtyardBodyRadius(regiment, unit, contact);
            DeckDestination goal;
            bool keep_bow_post = false;
            if (!on_ground) {
                if (directed) {
                    if (!directed_routes)
                        directed_routes.emplace(world, directed);
                    goal = directed_routes->Choose(from, radius, false);
                } else if (!overridden && !targeted && !unit.fortress_descending) {
                    goal = routes->Choose(from, radius, false, false, !autonomous);
                    if (goal.distance == NoRoute)
                        goal = routes->ChooseGate(from, radius, !autonomous);
                }
                if (goal.distance == NoRoute) {
                    if ((!directed && !holding) ||
                        !routes->SameDeck(from, from)) {
                        goal = routes->Choose(from, radius, true);
                        if (!overridden && !targeted && goal.distance != NoRoute)
                            unit.fortress_descending = true;
                    }
                    if (goal.distance == NoRoute && !overridden) {
                        if (const auto clear = FortressLadderDeckClearance(world, unit, unit.speed * dt))
                            goal = {*clear, Distance(from, *clear), false};
                    }
                }
            } else if (in_yard || in_outer_yard) {
                auto &file = in_yard ? inner_file : outer_file;
                goal = routes->ChooseYard(from, radius, regiment, file++, in_outer_yard);
            } else if (targeted && (!unit.archer || regiment.order->type == OrderType::MeleeAssault))
                goal = routes->ChooseGround(from, radius, targeted);
            else if (autonomous && !unit.archer) {
                goal = routes->ChooseGround(from, radius, nullptr, true);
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
            MoveCourtyardFile(world, unit, goal, radius, dt, contact);
            if (unit.slot_index < regiment.slots.size()) {
                if (!keep_bow_post) {
                    unit.slot = unit.pose;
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
    return moved;
}
} // namespace battle
