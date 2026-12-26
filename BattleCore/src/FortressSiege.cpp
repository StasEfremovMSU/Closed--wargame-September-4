#include "battle/FortressSiege.h"
#include "Fortress.h"
#include "LocalMelee.h"
#include "PassageTraffic.h"
#include "SiegeAssignments.h"
#include "battle/Combat.h"
#include "battle/Control.h"
#include "battle/MarchMission.h"
#include "battle/Formation.h"
#include "battle/FortressEquipment.h"
#include "battle/Terrain.h"
#include "battle/command/Services.h"
#include <iterator>
#include <map>
#include <numeric>
#include <set>

namespace battle {
namespace {
bool ContainsPoint(const Obstacle &area, Vec3 point) {
    return point.x >= area.min_x && point.x <= area.max_x &&
           point.y >= area.min_y && point.y <= area.max_y;
}
} // namespace

uint32_t FortressGateSegment(const World &world) {
    const auto &segments = world.scenario.siege_segments;
    const auto gate = std::ranges::find(segments, SiegeSegmentKind::Gate, &SiegeSegmentSpec::kind);
    return gate == segments.end() ? 0u : uint32_t(gate - segments.begin() + 1);
}

uint32_t FortressOuterGateSegment(const World &world) {
    const auto &segments = world.scenario.siege_segments;
    const auto gate = std::ranges::find(segments, SiegeSegmentKind::OuterGate, &SiegeSegmentSpec::kind);
    return gate == segments.end() ? 0u : uint32_t(gate - segments.begin() + 1);
}

static uint32_t BreachedOuterGate(const World &world) {
    for (uint32_t id = FortressOuterGateSegment(world); id && id <= world.siege_segments.size(); ++id)
        if (world.scenario.siege_segments[id - 1].kind == SiegeSegmentKind::OuterGate && !SiegeSegmentIntact(world, id))
            return id;
    return 0;
}

bool FortressOuterLineBreached(const World &world) {
    return BreachedOuterGate(world) != 0;
}

uint32_t FortressAssaultGateSegment(const World &world) {
    const auto outer = FortressOuterGateSegment(world);
    return outer && !FortressOuterLineBreached(world) ? outer : FortressGateSegment(world);
}

uint32_t SiegeSegmentAt(const World &world, Vec3 point) {
    const auto &segments = world.scenario.siege_segments;
    const auto segment = std::ranges::find_if(segments, [&](const SiegeSegmentSpec &spec) {
        return ContainsPoint(spec.bounds, point);
    });
    return segment == segments.end() ? 0u : uint32_t(segment - segments.begin() + 1);
}

bool SiegeSegmentIntact(const World &world, uint32_t id) {
    return id && id <= world.siege_segments.size() && world.siege_segments[id - 1].remaining_hits;
}
bool SiegeWallSectionCollapsed(const World &world, uint32_t id) {
    return id && id <= world.siege_segments.size() &&
           world.scenario.siege_segments[id - 1].kind == SiegeSegmentKind::Wall && !SiegeSegmentIntact(world, id);
}

Vec3 SiegeSegmentAimPoint(const World &world, uint32_t id) {
    if (!world.scenario.fortress || !id || id > world.scenario.siege_segments.size())
        return {};
    const auto &section = world.scenario.siege_segments[id - 1].bounds;
    const auto &fort = *world.scenario.fortress;
    return {(section.min_x + section.max_x) * .5f, (section.min_y + section.max_y) * .5f,
            fort.center.z + fort.walk_height * .5f};
}

bool IsSiegeAttacker(const World &world, int32_t team) {
    return world.scenario.fortress && !world.siege_segments.empty() &&
        team == 1 - world.scenario.fortress->defending_team;
}

bool FortressAllowsShot(const World &world, Vec3 from, Vec3 to) {
    const auto &fort = world.scenario.fortress;
    if (!fort)
        return true;
    if (world.siege_segments.empty())
        return FortressHasLineOfFire(*fort, from, to);
    return FortressHasLineOfFire(*fort, from, to, world.scenario.obstacles);
}

static void OpenSiegeSection(World &world, uint32_t id) {
    world.siege_segments[id - 1] = {};
    std::erase(world.scenario.obstacles, world.scenario.siege_segments[id - 1].bounds);
    for (auto &regiment : world.regiments) {
        if (regiment.siege_target == id)
            regiment.siege_target = 0;
        if (!regiment.wall_detachment)
            regiment.decision_tick = 0;
    }
}

bool DamageSiegeSegment(World &world, uint32_t id, UnitId source, unsigned hits, EventId cause) {
    if (!hits || !SiegeSegmentIntact(world, id))
        return false;
    const auto *actor = FindUnit(world, source);
    if (!actor || !IsSiegeAttacker(world, UnitTeam(world, *actor)))
        return false;
    const auto &spec = world.scenario.siege_segments[id - 1];
    const auto &fort = *world.scenario.fortress;
    // High-arc stones can clear the outer rampart. Gate assaults still need access to the ward.
    const bool plunging_fire = fort.castle_town && spec.kind == SiegeSegmentKind::Wall &&
        cause && actor->platform == BattlePlatform::Catapult;
    if (!plunging_fire && spec.kind != SiegeSegmentKind::OuterGate && FortressOuterGateSegment(world) &&
        !FortressOuterLineBreached(world) &&
        (fort.castle_town ? !InDaykanOuterCurtain(fort, actor->pose.position, fort.wall_half_thickness)
                          : spec.kind == SiegeSegmentKind::Gate))
        return false;
    auto &remaining = world.siege_segments[id - 1].remaining_hits;
    const auto lost = std::min(hits, remaining);
    remaining -= lost;
    const auto notify = [&](EventKind kind, float amount, std::string reason) {
        BattleEvent event{{world.next_event_id++}, world.tick + 1, kind, source, {}, actor->regiment,
                          amount, std::move(reason)};
        event.cause = cause;
        event.projectile = bool(cause);
        event.aim_point = SiegeSegmentAimPoint(world, id);
        event.siege_segment = id;
        world.events.push_back(std::move(event));
    };
    notify(EventKind::SiegeDamaged, float(lost),
           cause ? "catapult stone struck fortress" : "ram struck fortress gate");
    if (remaining)
        return true;

    OpenSiegeSection(world, id);
    notify(EventKind::SiegeBreached, 0.f, "fortress breach opened");
    if (spec.kind != SiegeSegmentKind::Wall)
        return true;

    const auto on_broken_walk = [&](Vec3 point) {
        return std::abs(point.z - (fort.center.z + fort.walk_height)) <= .18f &&
            ContainsPoint(spec.bounds, point) && !FortressDeckMeleePath(world, point, point);
    };
    std::vector<UnitId> casualties;
    std::vector<std::pair<const UnitState *, float>> drops;
    for (auto &unit : world.units) {
        if (!on_broken_walk(unit.pose.position))
            continue;
        const auto *regiment = FindRegiment(world, unit.regiment);
        if (unit.alive) {
            if (unit.time_skiff || (regiment && regiment->flight_altitude != FlightAltitude::Ground) ||
                IsSiegeEquipmentCrew(world, unit.id))
                continue;
            casualties.push_back(unit.id);
        }
        drops.emplace_back(&unit, unit.pose.position.z - fort.center.z);
        ClearPersonalActions(unit);
        unit.pose.position.z = fort.center.z;
        unit.desired_velocity = unit.contact_travel = {};
    }
    ApplyStructuralCasualties(world, casualties, source, cause, bool(cause), "wall walk collapsed");
    for (const auto &[unit, height] : drops)
        world.events.push_back({{world.next_event_id++}, world.tick + 1, EventKind::CorpseDropped,
                                source, unit->id, unit->regiment, height, "corpse fell from collapsed wall"});
    return true;
}

std::optional<GatehouseRoof> FortressGatehouseRoof(const World &world, uint32_t id) {
    const auto &fort = world.scenario.fortress;
    if (!fort || !id || id > world.scenario.siege_segments.size())
        return {};
    const auto &gate = world.scenario.siege_segments[id - 1];
    if (gate.kind == SiegeSegmentKind::Gate) {
        // Palaepaphos has an open bent entrance court with separate wall walks.
        if (ActivePalaepaphosCourt(*fort, world.scenario.obstacles))
            return {};
        const auto bounds = MarchFortressGatehouse(*fort);
        return GatehouseRoof{bounds, {.5f * (bounds.min_x + bounds.max_x), .5f * (bounds.min_y + bounds.max_y),
                                     fort->center.z + MarchFortressGateWalkHeight(*fort)}};
    }
    if (gate.kind != SiegeSegmentKind::OuterGate)
        return {};
    const float scale = fort->wall_half_thickness / .8f;
    const auto decks = MarchAuxiliaryFortressDecks(*fort);
    const auto roof = std::ranges::find_if(decks, [&](const auto &deck) {
        return deck.kind == MarchFortressDeckKind::Gatehouse && ContainsPoint(gate.bounds, deck.center * scale);
    });
    if (roof == decks.end())
        return {};
    const auto center = roof->center * scale;
    const auto extent = roof->half_extent * scale;
    return GatehouseRoof{{center.x - extent.x, center.y - extent.y, center.x + extent.x, center.y + extent.y},
                         center + Vec3{0.f, 0.f, fort->center.z}};
}

bool OnGatehouseRoof(const GatehouseRoof &roof, Vec3 point, float tolerance) {
    return std::abs(point.z - roof.center.z) <= tolerance && ContainsPoint(roof.bounds, point);
}

bool CanOccupyGatehouse(const World &world, const UnitState &unit) {
    if (!unit.alive || unit.control == ControlMode::PlayerControlled || unit.troop == UnitTroop::Mounted ||
        unit.platform != BattlePlatform::None || unit.time_skiff)
        return false;
    const auto *company = FindRegiment(world, unit.regiment);
    return company && IsSiegeAttacker(world, company->team) && !company->wall_detachment &&
        company->flight_altitude == FlightAltitude::Ground && !FortressAssaultOrdersOverride(world, *company) &&
        !IsSiegeEquipmentCrew(world, unit.id);
}

std::array<Vec3, 8> GatehouseGuardPosts(const World &world, uint32_t gate, const GatehouseRoof &roof) {
    const auto &section = world.scenario.siege_segments[gate - 1];
    const auto &door = section.bounds;
    // The inner gate's collider spans its entire tunnel on the west wall.
    const bool east_west = section.kind == SiegeSegmentKind::Gate ||
        door.max_x - door.min_x < door.max_y - door.min_y;
    const float width = roof.bounds.max_x - roof.bounds.min_x;
    const float depth = roof.bounds.max_y - roof.bounds.min_y;
    std::array<Vec3, 8> posts;
    size_t i = 0;
    // Two rows on each side of the ladder axis. Keep the landings and
    // through route clear while leaving a choice of sheltered positions.
    for (const float bank : {-.39f, -.19f, .19f, .39f})
        for (const float along : {-.23f, .23f})
            posts[i++] = roof.center + Vec3{width * (east_west ? bank : along),
                                          depth * (east_west ? along : bank), 0.f};
    return posts;
}

bool HasReservedGateGuardPost(const World &world, const UnitState &unit) {
    const auto &fort = world.scenario.fortress;
    if (!fort || !fort->castle_town || unit.slot.position.z <= fort->center.z ||
        std::abs(unit.pose.position.z - unit.slot.position.z) > .12f * (fort->wall_half_thickness / .8f))
        return false;
    for (uint32_t id = 1; id <= world.siege_segments.size(); ++id) {
        const auto &state = world.siege_segments[id - 1];
        if (!state.remaining_hits && !IsCapturedFortressGate(state))
            continue;
        const auto roof = FortressGatehouseRoof(world, id);
        if (!roof || !OnGatehouseRoof(*roof, unit.pose.position, .12f * (fort->wall_half_thickness / .8f)))
            continue;
        const auto posts = GatehouseGuardPosts(world, id, *roof);
        if (std::ranges::find(posts, unit.slot.position) != posts.end() && CanOccupyGatehouse(world, unit))
            return true;
    }
    return false;
}

namespace {
std::array<int, 8> GatehouseExposure(const World &world, std::span<const Vec3, 8> posts) {
    const auto &fort = *world.scenario.fortress;
    auto towers = MarchFortressTowers(fort);
    for (auto &point : towers)
        point.z = fort.center.z + MarchFortressTowerWalkHeight(fort);
    std::array<int, 8> exposure{};
    for (size_t i = 0; i < posts.size(); ++i) {
        const auto post = posts[i];
        const auto assess = [&](Vec3 from) {
            const auto shot = EvaluateTerrainShot(from, post, world.scenario.obstacles);
            if (!shot.blocked && FortressAllowsShot(world, from, post) &&
                (!world.scenario.hill || HillHasLineOfSight(*world.scenario.hill, from, post)))
                exposure[i] += 4 + shot.shooting_modifier;
        };
        assess(fort.center);
        for (const auto point : towers)
            assess(point);
    }
    return exposure;
}

struct GatehouseOccupation {
    uint32_t id;
    GatehouseRoof roof;
    std::array<Vec3, 8> posts;
    std::array<UnitState *, 8> guards{};
    std::array<UnitState *, FortressGateGuardCount> arrivals{};
    size_t guard_count{}, arrival_count{};
    bool defended{};

    void NoteArrival(UnitState &unit) {
        // A figure keeps the post reserved on its first eligible step onto the
        // roof. Figures first seen in the same step are visited in unit ID order.
        const auto seat = std::ranges::find(posts, unit.slot.position);
        if (seat != posts.end() && !guards[seat - posts.begin()] && guard_count < FortressGateGuardCount) {
            guards[seat - posts.begin()] = &unit;
            ++guard_count;
        } else if (arrival_count < arrivals.size()) {
            arrivals[arrival_count++] = &unit;
        }
    }

    const UnitState *AssignVacancies(const World &world) {
        if (arrival_count && guard_count < FortressGateGuardCount) {
            const auto exposure = GatehouseExposure(world, posts);
            for (size_t i = 0; i < arrival_count && guard_count < FortressGateGuardCount; ++i) {
                auto &unit = *arrivals[i];
                size_t seat = posts.size();
                for (size_t j = 0; j < posts.size(); ++j) {
                    if (guards[j])
                        continue;
                    const auto priority = [&](size_t p) {
                        return std::tuple{exposure[p],
                            -Distance(posts[p], world.scenario.fortress->center),
                            Distance(posts[p], unit.pose.position), p};
                    };
                    if (seat == posts.size() || priority(j) < priority(seat))
                        seat = j;
                }
                unit.slot.position = posts[seat];
                unit.fortress_descending = false;
                guards[seat] = &unit;
                ++guard_count;
            }
        }
        const auto first = std::ranges::find_if(guards, [](const auto *unit) { return unit != nullptr; });
        return first == guards.end() ? nullptr : *first;
    }
};

bool GatehouseDoorOccupied(const World &world, uint32_t id, const GatehouseRoof &roof) {
    if (std::ranges::any_of(world.regiments, [id](const RegimentState &regiment) {
        return !regiment.units.empty() && regiment.fortress_transit && regiment.fortress_transit->segment == id;
    }) || SiegeEquipmentOccupiesDoorway(world, id))
        return true;
    const auto &door = world.scenario.siege_segments[id - 1].bounds;
    float max_radius = .38f;
    for (const auto &regiment : world.regiments)
        max_radius = std::max(max_radius, regiment.formation.body_radius_m);
    return std::ranges::any_of(world.units, [&](const UnitState &unit) {
        const auto point = unit.pose.position;
        const auto overlaps = [&](float radius) {
            return point.x >= door.min_x - radius && point.x <= door.max_x + radius &&
                point.y >= door.min_y - radius && point.y <= door.max_y + radius;
        };
        if (!unit.alive || point.z >= roof.center.z - .18f || !overlaps(max_radius))
            return false;
        const auto *company = FindRegiment(world, unit.regiment);
        return overlaps(company ? company->formation.body_radius_m : .38f);
    });
}

void UpdateGatehouseDoor(World &world, uint32_t id, const GatehouseRoof &roof,
                         const UnitState *occupant, bool defended, float tolerance) {
    auto &state = world.siege_segments[id - 1];
    auto &progress = state.gate_capture_ticks;
    const auto &fort = *world.scenario.fortress;
    if (IsCapturedFortressGate(state)) {
        if (!occupant && !GatehouseDoorOccupied(world, id, roof)) {
            state = {SiegeGateHits - (progress - FortressGateCaptureTicks), 0};
            world.scenario.obstacles.push_back(world.scenario.siege_segments[id - 1].bounds);
            for (auto &regiment : world.regiments)
                if (!regiment.wall_detachment)
                    regiment.decision_tick = 0;
        }
        return;
    }
    if (defended || !occupant) {
        progress = 0;
        return;
    }
    // A cleared fight gives immediate control. An already empty roof must
    // be held long enough to distinguish occupation from a passing file.
    const bool won_fight = std::ranges::any_of(world.events, [&](const auto &event) {
        if (event.kind != EventKind::Died)
            return false;
        const auto *unit = FindUnit(world, event.target);
        return unit && UnitTeam(world, *unit) == fort.defending_team &&
            OnGatehouseRoof(roof, unit->pose.position, tolerance) &&
            FortressDeckMeleePath(world, unit->pose.position, unit->pose.position);
    });
    if (!won_fight && ++progress < FortressGateCaptureTicks)
        return;
    const auto hits = state.remaining_hits;
    OpenSiegeSection(world, id);
    if (fort.castle_town)
        progress = FortressGateCaptureTicks + SiegeGateHits - hits;
    BattleEvent event{{world.next_event_id++}, world.tick + 1, EventKind::SiegeGateOpened,
                      occupant->id, {}, occupant->regiment, 0.f, "captured gatehouse opened"};
    event.siege_segment = id;
    world.events.push_back(std::move(event));
}
} // namespace

void AdvanceFortressGateCapture(World &world) {
    const auto &fort = world.scenario.fortress;
    if (!fort || world.siege_segments.empty())
        return;
    const float tolerance = .12f * (fort->wall_half_thickness / .8f);
    if (fort->castle_town) {
        std::vector<GatehouseOccupation> gates;
        for (uint32_t id = 1; id <= world.siege_segments.size(); ++id) {
            const auto &state = world.siege_segments[id - 1];
            if (state.remaining_hits || IsCapturedFortressGate(state))
                if (const auto roof = FortressGatehouseRoof(world, id))
                    gates.push_back({id, *roof, GatehouseGuardPosts(world, id, *roof)});
        }
        if (gates.empty())
            return;
        for (auto &unit : world.units) {
            if (!unit.alive || unit.pose.position.z <= fort->center.z)
                continue;
            for (auto &gate : gates) {
                if (!OnGatehouseRoof(gate.roof, unit.pose.position, tolerance))
                    continue;
                if (UnitTeam(world, unit) == fort->defending_team)
                    gate.defended = true;
                else if (CanOccupyGatehouse(world, unit))
                    gate.NoteArrival(unit);
                break;
            }
        }
        for (auto &gate : gates)
            UpdateGatehouseDoor(world, gate.id, gate.roof, gate.AssignVacancies(world), gate.defended, tolerance);
        return;
    }
    for (uint32_t id = 1; id <= world.siege_segments.size(); ++id) {
        if (!SiegeSegmentIntact(world, id))
            continue;
        const auto roof = FortressGatehouseRoof(world, id);
        if (!roof)
            continue;
        const auto on_roof = [&](const UnitState &unit) {
            const auto point = unit.pose.position;
            return OnGatehouseRoof(*roof, point, tolerance) &&
                FortressDeckMeleePath(world, point, point);
        };
        const UnitState *occupant = nullptr;
        bool defended = false;
        for (const auto &unit : world.units) {
            if (!unit.alive || !on_roof(unit))
                continue;
            const auto team = UnitTeam(world, unit);
            if (team == fort->defending_team) {
                defended = true;
                break;
            }
            if (!occupant && IsSiegeAttacker(world, team) && unit.troop != UnitTroop::Mounted &&
                unit.platform == BattlePlatform::None && !IsSiegeEquipmentCrew(world, unit.id)) {
                const auto *company = FindRegiment(world, unit.regiment);
                if (!company || !company->panic)
                    occupant = &unit;
            }
        }
        UpdateGatehouseDoor(world, id, *roof, occupant, defended, tolerance);
    }
}

namespace {
constexpr int SiegeStagePriority = PlayerOrderPriority - 2;

struct Approach {
    Vec3 inward, lateral;
    float half_depth, half_width, yaw;
    Vec3 Position(const MarchFortress &fort, float depth, float lane) const {
        return fort.center + inward * (depth - half_depth) + lateral * lane;
    }
};

Approach ForSide(const MarchFortress &fort, Vec3 point) {
    const auto local = point - fort.center;
    if (std::abs(local.x) / fort.half_width >= std::abs(local.y) / fort.half_height) {
        const float toward = local.x < 0.f ? 1.f : -1.f;
        return {{toward, 0.f, 0.f}, {0.f, toward, 0.f}, fort.half_width, fort.half_height,
                toward > 0.f ? 0.f : Pi};
    }
    const float toward = local.y < 0.f ? 1.f : -1.f;
    return {{0.f, toward, 0.f}, {-toward, 0.f, 0.f}, fort.half_height, fort.half_width, toward * Pi * .5f};
}

Approach ForOuterGate(const MarchFortress &fort, const Obstacle &gate, Vec3 center) {
    // The thin dimension of the door determines the approach axis.
    const auto point = gate.max_x - gate.min_x < gate.max_y - gate.min_y
        ? Vec3{center.x, fort.center.y, center.z}
        : Vec3{fort.center.x, center.y, center.z};
    return ForSide(fort, point);
}

bool FootRegiment(const World &world, const RegimentState &regiment) {
    return !regiment.units.empty() && std::ranges::all_of(regiment.units, [&](UnitId id) {
        const auto *man = FindUnit(world, id);
        return man->troop != UnitTroop::Mounted && man->platform == BattlePlatform::None;
    });
}

float SiegeBowRange(const World &world, const RegimentState &regiment) {
    size_t shooters = 0;
    float range = 0.f;
    for (const auto id : regiment.units) {
        const auto &unit = *FindUnit(world, id);
        if (!unit.alive || !unit.archer ||
            (unit.ranged_weapon != RangedWeapon::Bow && unit.ranged_weapon != RangedWeapon::Crossbow))
            continue;
        ++shooters;
        if (HasProjectileAmmunition(world, unit))
            range = std::max(range, BaseProjectileRange(unit));
    }
    return shooters > regiment.units.size() / 2 ? range : 0.f;
}

void DeploySiegeBowFormation(World &world, const NavigationService &nav, RegimentState &regiment) {
    if (regiment.formation.shape != FormationShape::Rectangle || regiment.melee_engaged ||
        regiment.disordered)
        return;
    auto formation = regiment.formation;
    formation.shape = FormationShape::OpenOrder;
    if (!CanReformRegimentHere(world, regiment, formation))
        return;
    if (regiment.order && regiment.order->status == OrderStatus::Active &&
        regiment.order->type == OrderType::MoveTo) {
        RegimentState candidate = regiment;
        candidate.formation = formation;
        const Pose destination{regiment.order->point, regiment.order->facing.value_or(regiment.pose.yaw)};
        if (FindFormationRoute(nav, world, candidate, destination).status != Status::Ok)
            return;
    }
    ReformRegiment(world, regiment.id, formation);
}

bool FacesDefendedWall(const World &world, const RegimentState &regiment) {
    const auto &fort = *world.scenario.fortress;
    constexpr float approach_range = 18.f;
    constexpr float wall_post_reach = 5.f;
    const auto distance = [](Vec3 point, const Obstacle &bounds) {
        return std::hypot(point.x - std::clamp(point.x, bounds.min_x, bounds.max_x),
                          point.y - std::clamp(point.y, bounds.min_y, bounds.max_y));
    };
    for (uint32_t id = 1; id <= world.siege_segments.size(); ++id) {
        const auto &section = world.scenario.siege_segments[id - 1];
        if (!SiegeSegmentIntact(world, id) || distance(regiment.pose.position, section.bounds) > approach_range)
            continue;
        if (std::ranges::any_of(world.units, [&](const UnitState &unit) {
                return unit.alive && unit.archer && HasProjectileAmmunition(world, unit) &&
                    unit.pose.position.z >= fort.center.z + .5f * fort.walk_height &&
                    distance(unit.pose.position, section.bounds) <= wall_post_reach &&
                    UnitTeam(world, unit) == fort.defending_team;
            }))
            return true;
    }
    return false;
}

void SetSiegeTestudo(World &world, const RegimentState &regiment, bool covered_approach) {
    if (regiment.melee_engaged ||
        (regiment.formation.shape != FormationShape::Rectangle && regiment.formation.shape != FormationShape::Testudo))
        return;
    auto formation = regiment.formation;
    formation.shape = covered_approach ? FormationShape::Testudo : FormationShape::Rectangle;
    if (formation.shape != regiment.formation.shape && CanReformRegimentHere(world, regiment, formation))
        ReformRegiment(world, regiment.id, formation);
}

float TransitMouth(const MarchFortress &fort, bool exterior, Vec3 extents, Vec3 axis, float radius) {
    // Exterior jambs extend beyond the wooden doors. Line up before the full gatehouse
    // so the corner files can join without a diagonal leg through its masonry.
    const float half_passage = exterior ? 2.38f * (fort.wall_half_thickness / .8f)
                                        : std::abs(Dot(extents, axis));
    return half_passage + radius + .15f;
}

bool BreachLaneTerrainClear(const World &world, Vec3 entry, Vec3 exit, Vec3 direction, float radius) {
    return UnitTerrainLimit(world, entry, exit + direction * PassageExitStep(radius), radius) >= 1.f;
}

std::optional<FortressTransit> FindTransit(const World &world, const RegimentState &regiment, Pose goal,
                                           uint32_t required_segment = 0, bool *wait_for_passage = nullptr,
                                           std::optional<Vec3> lane_peak = {}) {
    const auto &fort = world.scenario.fortress;
    if (!fort || !FootRegiment(world, regiment) || regiment.wall_detachment ||
        std::abs(goal.position.z - fort->center.z) > .25f ||
        std::abs(regiment.pose.position.z - fort->center.z) > .25f)
        return {};
    const bool inward = InFortressCourtyard(*fort, goal.position);
    const bool crosses_citadel = inward != InFortressCourtyard(*fort, regiment.pose.position);
    const auto court = ActivePalaepaphosCourt(*fort, world.scenario.obstacles);
    const auto outer_court_gate = court ? FortressOuterGateSegment(world) : 0;
    const auto inner_court_gate = court ? FortressGateSegment(world) : 0;
    const float radius = regiment.formation.body_radius_m;
    const auto posts = BuildFormationSlots(regiment.formation, goal, uint32_t(regiment.slots.size()));
    float best_distance = std::numeric_limits<float>::max();
    bool best_blocked = false;
    std::optional<FortressTransit> best;
    for (uint32_t id = 1; id <= world.siege_segments.size(); ++id) {
        if ((required_segment && id != required_segment) || SiegeSegmentIntact(world, id))
            continue;
        const auto &spec = world.scenario.siege_segments[id - 1];
        if (outer_court_gate && (id == outer_court_gate ||
            (id == inner_court_gate && SiegeSegmentIntact(world, outer_court_gate))))
            continue;
        const auto &box = inward && outer_court_gate && id == inner_court_gate
            ? world.scenario.siege_segments[outer_court_gate - 1].bounds : spec.bounds;
        const Vec3 center{.5f * (box.min_x + box.max_x), .5f * (box.min_y + box.max_y), fort->center.z};
        const bool exterior = spec.kind == SiegeSegmentKind::OuterGate;
        if (exterior == crosses_citadel)
            continue;
        const auto side = exterior ? ForOuterGate(*fort, box, center) : ForSide(*fort, center);
        const Vec3 extents{.5f * (box.max_x - box.min_x), .5f * (box.max_y - box.min_y), 0.f};
        const float width = 2.f * std::abs(Dot(extents, side.lateral));
        if (width < 2.f * radius + .2f)
            continue;
        const bool enters = exterior ? Dot(goal.position - center, side.inward) > 0.f : inward;
        const Vec3 axis = side.inward * (enters ? 1.f : -1.f);
        const float mouth = TransitMouth(*fort, exterior, extents, axis, radius);
        const Vec3 entry = center - axis * mouth;
        const Vec3 exit = center + axis * mouth;
        if (UsesTacticalBreachLane(world, {.segment = id})) {
            const auto broad = width >= std::max(4.5f * fort->wall_half_thickness / .8f, 4.f * radius + .6f);
            const std::array offsets{broad ? -.25f * width : 0.f, .25f * width};
            for (float offset : std::span(offsets).first(broad ? 2 : 1)) {
                const auto shift = side.lateral * offset;
                if (broad && lane_peak && std::abs(Dot(*lane_peak - center - shift, side.lateral)) > .05f)
                    continue;
                const FortressTransit path{.segment = id, .entry = entry + shift,
                    .exit = exit + shift, .destination = goal};
                const auto step = path.exit + axis * PassageExitStep(radius);
                if (Dot(regiment.pose.position - path.entry, axis) > .05f ||
                    UnitTerrainLimit(world, regiment.pose.position, path.entry, radius) < 1.f ||
                    !BreachLaneTerrainClear(world, path.entry, path.exit, axis, radius) ||
                    std::ranges::any_of(posts, [&](Pose post) {
                        if (const auto &field = world.scenario.field_bounds;
                            field && (std::abs(post.position.x) + radius > field->half_width_m ||
                                      std::abs(post.position.y) + radius > field->half_height_m))
                            return true;
                        return Dot(post.position - step, axis) < 0.f ||
                            UnitTerrainLimit(world, step, post.position, radius) < 1.f;
                    }))
                    continue;
                const auto distance = Distance(regiment.pose.position, path.entry) + Distance(step, goal.position);
                const bool blocked = BreachLaneReserved(world, regiment, path) ||
                    (wait_for_passage && FindFortressPassageFiles(world, regiment, path).Blocked());
                if (best && std::pair{blocked, distance} >= std::pair{best_blocked, best_distance})
                    continue;
                best = path;
                best_distance = distance;
                best_blocked = blocked;
            }
            continue;
        }
        if (Dot(regiment.pose.position - entry, axis) > .05f ||
            Dot(goal.position - exit, axis) < 0.f ||
            UnitTerrainLimit(world, entry, exit, radius) < 1.f ||
            UnitTerrainLimit(world, regiment.pose.position, entry, radius) < 1.f)
            continue;
        // A file can turn inside the open court before spreading into formation.
        auto fan_out = exit;
        if (court && id == inner_court_gate && (inward || outer_court_gate)) {
            for (const auto turn : inward ? court->Passage() : court->ExitPassage()) {
                if (UnitTerrainLimit(world, fan_out, turn, radius) < 1.f)
                    break;
                fan_out = turn;
            }
        }
        const float distance = Distance(regiment.pose.position, entry) + Distance(exit, goal.position);
        if ((best && !best_blocked && distance >= best_distance) || std::ranges::any_of(posts, [&](Pose post) {
                if (const auto &field = world.scenario.field_bounds;
                    field && (std::abs(post.position.x) + radius > field->half_width_m ||
                              std::abs(post.position.y) + radius > field->half_height_m))
                    return true;
                return Dot(post.position - exit, axis) < 0.f ||
                       (UnitTerrainLimit(world, exit, post.position, radius) < 1.f &&
                        (fan_out == exit || UnitTerrainLimit(world, fan_out, post.position, radius) < 1.f));
            }))
            continue;
        const FortressTransit candidate{.segment = id, .entry = entry, .exit = exit, .destination = goal};
        const bool blocked = wait_for_passage && FindFortressPassageFiles(world, regiment, candidate).Blocked();
        if (best && std::pair{blocked, distance} >= std::pair{best_blocked, best_distance})
            continue;
        best_distance = distance;
        best_blocked = blocked;
        best = candidate;
    }
    if (wait_for_passage)
        *wait_for_passage = best_blocked;
    return best;
}

bool EquipmentReserved(const World &world, const RegimentState &regiment) {
    return std::ranges::any_of(world.siege_equipment, [&](const SiegeEquipmentState &equipment) {
        return equipment.crew_regiment == regiment.id &&
            (equipment.phase == SiegeEquipmentPhase::Approaching || equipment.phase == SiegeEquipmentPhase::Carrying ||
             equipment.phase == SiegeEquipmentPhase::Striking || equipment.phase == SiegeEquipmentPhase::Withdrawing ||
             equipment.phase == SiegeEquipmentPhase::Raising);
    });
}

bool LiveOrder(const RegimentState &regiment, int priority) {
    return regiment.order && regiment.order->priority == priority &&
           (regiment.order->status == OrderStatus::Active || regiment.order->status == OrderStatus::Pending);
}

bool StalledSiegeStage(const RegimentState &regiment, Tick tick) {
    const auto &order = regiment.order;
    const auto &lane = regiment.march_lane;
    if (!order || order->priority != SiegeStagePriority || order->status != OrderStatus::Active ||
        order->type != OrderType::MoveTo || !lane || lane->order != order->id ||
        !lane->detour.empty() || lane->stalled_seconds < MarchLane::StallSeconds)
        return false;
    // The march controller spends no recovery attempts while yielding to an
    // allied move. Give that order time to clear, then look for another lane.
    constexpr Tick AlliedWaitGrace = 80;
    const auto since_delivery = tick - std::min(tick, order->delivery_tick);
    return lane->recovery_attempts == MarchLane::MaxAttempts ||
        (lane->yield_to && regiment.march_launch_age == 0.f && since_delivery >= AlliedWaitGrace);
}

bool ImmuneToSiegeAI(const World &world, const RegimentState &regiment) {
    return regiment.units.empty() || regiment.panic || regiment.wall_detachment ||
           regiment.following_officer || IsDeploying(world, regiment) ||
           (regiment.order && (regiment.order->player_direct || regiment.order->priority >= PlayerOrderPriority)) ||
           EquipmentReserved(world, regiment);
}

std::set<RegimentId> PlayerSiegeRegiments(const World &world) {
    std::set<RegimentId> recipients;
    if (const auto *officer = FindUnit(world, world.controlled); officer && officer->regiment)
        recipients.insert(officer->regiment);
    const auto add_order = [&](const Order &order) {
        if ((order.player_direct || order.priority >= PlayerOrderPriority) &&
            (!order.expiry_tick || order.expiry_tick > world.tick))
            recipients.insert(order.recipient);
    };
    const auto add_task = [&](const command::CommandTask &task) {
        if (!world.command_state || !task.author || task.priority < PlayerOrderPriority ||
            task.status >= command::TaskStatus::Completed ||
            (task.expiry_tick && *task.expiry_tick <= world.tick))
            return;
        const auto assigned = command::OwnedRegiments(world.command_state->hierarchy, task.recipient);
        recipients.insert(assigned.begin(), assigned.end());
    };
    for (const auto &order : world.pending_orders)
        add_order(order);
    for (const auto &queued : world.commands) {
        if (queued.command.kind == CommandKind::IssueOrder)
            add_order(queued.command.order);
        else if (queued.command.kind == CommandKind::IssueCommandTask)
            add_task(queued.command.command_task);
    }
    if (world.command_state) {
        for (const auto &node : world.command_state->nodes)
            for (const auto &task : node.orders)
                add_task(task);
        for (const auto &message : world.command_state->communications.messages)
            if (message.status == command::DeliveryStatus::Queued ||
                message.status == command::DeliveryStatus::InTransit)
                if (const auto *task = std::get_if<command::CommandTask>(&message.payload))
                    add_task(*task);
    }
    return recipients;
}

void StageRegiment(World &world, const RegimentState &regiment, Vec3 target, float yaw) {
    if (LiveOrder(regiment, SiegeStagePriority) && regiment.order->point == target)
        return;
    if (regiment.order && regiment.order->priority == SiegeStagePriority &&
        regiment.order->status == OrderStatus::Failed && world.tick % 20 != regiment.id.value % 20)
        return;
    Order order;
    order.recipient = regiment.id;
    order.type = Distance(regiment.pose.position, target) < .75f ? OrderType::HoldLine : OrderType::MoveTo;
    order.point = target;
    order.facing = yaw;
    order.priority = SiegeStagePriority;
    order.created_tick = order.delivery_tick = world.tick;
    SubmitOrder(world, order);
}

bool SiegePostFree(const World &world, const RegimentState &regiment, Pose post, RegimentId departing = {});

class EquipmentApproachNavigation final : public NavigationService {
public:
    explicit EquipmentApproachNavigation(const NavigationService &navigation) : navigation_(navigation) {}

    PathResult FindPath(const PathRequest &request) const override {
        // Grid nodes are reached only through a permitted edge. Limit the
        // search without persisting an incomplete result as a disconnection.
        auto limited = request;
        limited.segment_clear = [&](Pose from, Pose to) {
            if (!remaining_)
                return false;
            --remaining_;
            return !request.segment_clear || request.segment_clear(from, to);
        };
        return navigation_.FindPath(limited);
    }

private:
    const NavigationService &navigation_;
    mutable unsigned remaining_{2048};
};

void StageFootRegiment(World &world, const NavigationService &nav, const RegimentState &regiment,
                       const Approach &side, Pose preferred, bool short_range, bool check_bow_route = false) {
    constexpr Tick RetryTicks = 40;
    if (check_bow_route && regiment.order && regiment.order->priority == SiegeStagePriority &&
        regiment.order->type == OrderType::MoveTo && regiment.order->status == OrderStatus::Completed &&
        Distance(regiment.pose.position, regiment.order->point) < .75f) {
        StageRegiment(world, regiment, regiment.pose.position, regiment.pose.yaw);
        return;
    }
    if (check_bow_route && ((world.tick > 1 && world.tick % RetryTicks != regiment.id.value % RetryTicks) ||
        (LiveOrder(regiment, SiegeStagePriority) && regiment.order->type == OrderType::MoveTo &&
         regiment.waypoint < regiment.route.size() && !StalledSiegeStage(regiment, world.tick))))
        return;
    preferred.position = ClearFortressRamApproach(world, nav, regiment, preferred);
    if (check_bow_route && Dot(preferred.position - regiment.pose.position, side.inward) < -.75f)
        return;
    const auto size = Footprint(regiment);
    const auto fit = [&](Pose post) {
        return check_bow_route ? SiegePostFree(world, regiment, post) : FormationTerrainFits(world, post, size);
    };
    const auto direct = [&](Pose post) {
        return !check_bow_route || post == regiment.pose ||
            FindFormationRoute(FlatNavigationService{}, world, regiment, post).status == Status::Ok;
    };
    std::optional<Pose> detour;
    if (fit(preferred)) {
        if (direct(preferred)) {
            StageRegiment(world, regiment, preferred.position, preferred.yaw);
            return;
        }
        detour = preferred;
    }

    std::optional<Vec3> waiting_post;
    if (regiment.order && regiment.order->priority == SiegeStagePriority &&
        regiment.order->status <= OrderStatus::Completed &&
        fit({regiment.order->point, preferred.yaw})) {
        const auto cleared = ClearFortressRamApproach(world, nav, regiment, {regiment.order->point, preferred.yaw});
        if (direct({cleared, preferred.yaw})) {
            StageRegiment(world, regiment, cleared, preferred.yaw);
            // A short-range company can close again when a forward post opens.
            if (!short_range || regiment.order->type != OrderType::HoldLine)
                return;
            waiting_post = cleared;
        }
    }
    if (world.tick % RetryTicks != regiment.id.value % RetryTicks)
        return;

    const auto overlaps_post = [&](const Order &order, Pose post) {
        if (order.recipient == regiment.id || order.priority != SiegeStagePriority ||
            order.status > OrderStatus::Completed)
            return false;
        const auto *other = FindRegiment(world, order.recipient);
        return other && !other->units.empty() &&
            RectanglesOverlap(post, size, {order.point, order.facing.value_or(other->pose.yaw)}, Footprint(*other));
    };
    const float shoulder = .5f * size.width_m + .5f;
    // Include rear ranks so echelons can advance even when the foremost posts
    // are separated from them by a stone return or another company.
    const std::array retreats{0.f, 2.f, .5f * size.depth_m + 2.f, size.depth_m + 2.f,
                              2.f * size.depth_m + 2.f, 3.f * size.depth_m + 2.f};
    const std::array offsets{0.f, -shoulder, shoulder};
    const auto count = retreats.size() * offsets.size() - 1;
    constexpr unsigned MaxRoutes = 2;
    const auto start = world.tick / RetryTicks * MaxRoutes % count;
    unsigned route_attempts = 0;
    for (size_t step = 0; step < count; ++step) {
        const auto index = 1 + (start + step) % count;
        const float retreat = retreats[index / offsets.size()];
        const float offset = offsets[index % offsets.size()];
        Pose post{preferred.position - side.inward * retreat + side.lateral * offset, preferred.yaw};
        if ((check_bow_route && Dot(post.position - regiment.pose.position, side.inward) < 0.f) || !fit(post))
            continue;
        post.position = ClearFortressRamApproach(world, nav, regiment, post);
        if ((waiting_post && Dot(post.position - *waiting_post, side.inward) < .5f) ||
            std::ranges::any_of(world.regiments, [&](const auto &other) {
                return other.order && overlaps_post(*other.order, post);
            }) || std::ranges::any_of(world.pending_orders, [&](const auto &order) {
                return overlaps_post(order, post);
            }))
            continue;
        const auto reachable = check_bow_route ? direct(post) :
            FindFormationRoute(nav, world, regiment, post).status == Status::Ok;
        if (reachable) {
            StageRegiment(world, regiment, post.position, post.yaw);
            return;
        }
        if (check_bow_route) {
            if (!detour)
                detour = post;
            continue;
        }
        if (++route_attempts == MaxRoutes)
            return;
    }
    if (detour && FindFormationRoute(EquipmentApproachNavigation(nav), world, regiment, *detour).status == Status::Ok)
        StageRegiment(world, regiment, detour->position, detour->yaw);
}

void StageDefendingBows(World &world, const NavigationService &nav, RegimentState &regiment, float range) {
    DeploySiegeBowFormation(world, nav, regiment);
    if (world.tick % 20 != regiment.id.value % 20 || regiment.melee_engaged ||
        LiveOrder(regiment, SiegeStagePriority) || regiment.speed <= 0.f)
        return;
    const auto gate = FortressGateSegment(world);
    if (!gate || SiegeSegmentIntact(world, gate))
        return;
    const auto &fort = *world.scenario.fortress;
    auto gate_point = SiegeSegmentAimPoint(world, gate);
    gate_point.z = fort.center.z;
    if (Distance(regiment.pose.position, gate_point) > range)
        return;
    const auto side = ForSide(fort, gate_point);
    const auto size = Footprint(regiment);
    const float stand_off = .5f * size.depth_m + fort.wall_half_thickness + 2.5f;
    const Pose post{gate_point + side.inward * stand_off, side.yaw + Pi};
    const bool threatened = std::ranges::any_of(world.units, [&](const UnitState &unit) {
        return unit.alive && UnitTeam(world, unit) != regiment.team &&
            Dot(unit.pose.position - gate_point, side.inward) < 0.f &&
            ProjectileDistance(unit.pose.position, post.position) < range &&
            !EvaluateTerrainShot(post.position, unit.pose.position, world.scenario.obstacles).blocked;
    });
    if (threatened && InFortressCourtyard(fort, post.position) && FormationTerrainFits(world, post, size) &&
        FindFormationRoute(nav, world, regiment, post).status == Status::Ok)
        StageRegiment(world, regiment, post.position, post.yaw);
}

bool InBatteryRange(const World &world, const UnitState &gun) {
    for (uint32_t id = 1; id <= world.siege_segments.size(); ++id) {
        if (!SiegeSegmentIntact(world, id))
            continue;
        const auto point = SiegeSegmentAimPoint(world, id);
        const float range = ProjectileDistance(gun.pose.position, point);
        if (range >= 15.f && range <= ProjectileRange(world, gun, point))
            return true;
    }
    return false;
}

void EngageCourtyard(World &world, const RegimentState &regiment) {
    const auto holding = LiveOrder(regiment, SiegeAssaultPriority);
    if (holding && (regiment.order->type != OrderType::HoldLine || world.tick % 20 != regiment.id.value % 20))
        return;
    const auto &fort = *world.scenario.fortress;
    const auto courts = AssaultCourts(fort);
    const auto start = regiment.pose.position;
    // A company in a cleared enclosure can march as a formation. Contested
    // yards and routes too narrow for the frontage stay with individual files.
    if (regiment.speed > 0.f && !regiment.melee_engaged && !regiment.fortress_transit &&
        std::ranges::none_of(world.units, [&](const UnitState &unit) {
            return unit.alive && UnitTeam(world, unit) == fort.defending_team &&
                (InFortressCourtyard(fort, unit.pose.position) ||
                 (unit.pose.position.z > fort.center.z + .2f &&
                  (!fort.castle_town || (std::abs(unit.pose.position.x - fort.center.x) <= fort.half_width + 3.f &&
                                        std::abs(unit.pose.position.y - fort.center.y) <= fort.half_height + 3.f))));
        })) {
        const auto current = SiegeGroundScore(fort, courts, start);
        for (auto it = courts.rbegin(); it != courts.rend(); ++it) {
            const auto delta = it->position - start;
            const auto yaw = std::atan2(delta.y, delta.x);
            if (it->kind == SiegePotentialKind::OuterCourt || it->value <= current + 1.f ||
                !FormationTerrainFits(world, {it->position, yaw}, Footprint(regiment)) ||
                UnitTerrainLimit(world, start, it->position, regiment.formation.body_radius_m) < 1.f)
                continue;
            Order advance;
            advance.recipient = regiment.id;
            advance.type = OrderType::MoveTo;
            advance.point = it->position;
            advance.priority = SiegeAssaultPriority;
            advance.facing = yaw;
            advance.created_tick = advance.delivery_tick = world.tick;
            SubmitOrder(world, advance);
            return;
        }
    }
    if (holding)
        return;
    Order order;
    order.recipient = regiment.id;
    order.type = OrderType::HoldLine;
    order.point = regiment.pose.position;
    order.priority = SiegeAssaultPriority;
    order.created_tick = order.delivery_tick = world.tick;
    SubmitOrder(world, order);
}

struct AssaultProbes {
    unsigned remaining{4};
    std::vector<std::pair<uint32_t, RegimentId>> blocked;
    std::vector<uint32_t> observed_gates;

    bool Blocked(uint32_t segment, const RegimentState &regiment) const {
        return std::ranges::find(blocked, std::pair{segment, regiment.id}) != blocked.end();
    }

    bool PassageClear(World &world, const RegimentState &regiment, const FortressTransit &transit) {
        if (!FindFortressPassageFiles(world, regiment, transit).Blocked())
            return true;
        if (world.tick % 20 == 0 && std::ranges::find(observed_gates, transit.segment) == observed_gates.end() &&
            ObserveFortressGateJam(world, regiment, transit, true))
            observed_gates.push_back(transit.segment);
        blocked.emplace_back(transit.segment, regiment.id);
        return false;
    }

    std::optional<FortressTransit> Find(const World &world, const RegimentState &regiment, Pose goal,
                                        uint32_t segment) {
        if (remaining == 0)
            return {};
        --remaining;
        return FindTransit(world, regiment, goal, segment);
    }
};

bool BeginIngress(World &world, const RegimentState &regiment, std::set<uint32_t> &occupied_breaches,
                  std::optional<Vec3> gate_point, uint32_t wall = 0, AssaultProbes *probes = nullptr) {
    const auto &fort = *world.scenario.fortress;
    const auto side = ForSide(fort, gate_point && probes ? *gate_point :
                            wall ? SiegeSegmentAimPoint(world, wall) : regiment.pose.position);
    const auto size = Footprint(regiment);
    const float lane_room = side.half_width - fort.wall_half_thickness - .5f * size.width_m - .5f;
    if (lane_room < 0.f)
        return false;
    auto lane_point = wall ? SiegeSegmentAimPoint(world, wall) : regiment.pose.position;
    if (gate_point) {
        if (ForSide(fort, *gate_point).inward != side.inward)
            return false;
        lane_point = *gate_point;
    }
    Pose goal{side.Position(fort, side.half_depth, std::clamp(
        Dot(lane_point - fort.center, side.lateral), -lane_room, lane_room)), side.yaw};
    const auto court = gate_point ? ActivePalaepaphosCourt(fort, world.scenario.obstacles) : std::nullopt;
    if (court) {
        const auto outlet = court->Passage().back();
        goal.position.x = std::max(goal.position.x, outlet.x + .5f * size.depth_m + 2.f);
        goal.position.y = outlet.y;
    }
    const auto segment = gate_point && probes ? FortressGateSegment(world) : wall;
    const auto find = [&] {
        return probes ? probes->Find(world, regiment, goal, segment) : FindTransit(world, regiment, goal, wall);
    };
    std::optional<FortressTransit> transit;
    if (gate_point && fort.castle_town && side.inward.x > 0.f) {
        // The narrow courtyard apron lies between the gate piers and the keep. Find the
        // first berth that fits the present regiment, whose depth changes with losses.
        const float scale = fort.wall_half_thickness / .8f;
        constexpr unsigned Berths = 15;
        const auto first = probes ? world.tick / 10 % Berths : 0;
        for (unsigned index = 0; index < Berths && (!probes || probes->remaining); ++index) {
            const float clearance = 2.5f + .25f * float((first + index) % Berths);
            goal.position = {gate_point->x + .5f * size.depth_m + clearance * scale, gate_point->y, fort.center.z};
            if (FormationTerrainFits(world, goal, size) && (transit = find()))
                break;
        }
    } else {
        transit = find();
    }
    if (!transit || occupied_breaches.contains(transit->segment))
        return false;
    if (probes && !probes->PassageClear(world, regiment, *transit))
        return false;
    // The gate queue is assigned separately from the wall-breach clock. A
    // distant wall assault cannot reserve the main gate ahead of that queue.
    if ((transit->segment == FortressGateSegment(world)) != gate_point.has_value())
        return false;
    constexpr Tick GateApproachTimeout = 400;
    if (court && FortressOuterGateSegment(world) && LiveOrder(regiment, SiegeStagePriority) &&
        regiment.order->type == OrderType::MoveTo && world.tick - regiment.order->created_tick < GateApproachTimeout) {
        // The formation route can round an exterior return that the transit's
        // straight file approach cannot. Give the staging march time to clear it.
        const auto radius = regiment.formation.body_radius_m;
        const auto holding = transit->entry - side.inward * std::max(2.f, radius * 4.f + .5f);
        if (std::ranges::any_of(regiment.units, [&](UnitId id) {
                const auto &unit = *FindUnit(world, id);
                return unit.alive && unit.speed > 0.f && unit.control == ControlMode::FormationControlled &&
                    Dot(unit.pose.position - transit->entry, side.inward) < 0.f &&
                    UnitTerrainLimit(world, unit.pose.position, holding, radius) < 1.f &&
                    !IsFortressAssaultTrooper(world, unit) && !IsSiegeEquipmentCrew(world, id) &&
                    std::ranges::find(world.officers, id, &OfficerSpec::unit) == world.officers.end();
            }))
            return false;
    }
    Order order;
    order.recipient = regiment.id;
    order.type = OrderType::MoveTo;
    order.point = goal.position;
    order.facing = goal.yaw;
    order.priority = SiegeAssaultPriority;
    order.pace = MovementPace::Run;
    order.created_tick = order.delivery_tick = world.tick;
    if (SubmitOrder(world, order) != Status::Ok)
        return false;
    occupied_breaches.insert(transit->segment);
    return true;
}

bool BeginOuterIngress(World &world, const RegimentState &regiment, uint32_t gate, const Approach &side,
                       AssaultProbes *probes = nullptr) {
    auto center = SiegeSegmentAimPoint(world, gate);
    center.z = 0.f;
    const auto size = Footprint(regiment);
    const auto &fort = *world.scenario.fortress;
    const float scale = fort.wall_half_thickness / .8f;
    constexpr std::array lateral_offsets{0.f, -2.5f, 2.5f, -5.f, 5.f};
    // Files cross the gate on its axis. Buildings can prevent a whole
    // company reforming on that line even on an otherwise open street.
    for (const float lateral : std::span(lateral_offsets).first(fort.castle_town ? lateral_offsets.size() : 1)) {
        for (const float extra : {2.f, 4.f, 7.f, 11.f}) {
            if (probes && probes->remaining == 0)
                return false;
            const Pose goal{center + side.inward * (.5f * size.depth_m + extra) +
                                side.lateral * (lateral * scale), side.yaw};
            if ((fort.castle_town && !InDaykanOuterCurtain(fort, goal.position)) ||
                !FormationTerrainFits(world, goal, size) ||
                std::ranges::any_of(world.regiments, [&](const RegimentState &other) {
                    return other.id != regiment.id && other.team == regiment.team && !other.units.empty() &&
                        RectanglesOverlap(goal, size, other.pose, Footprint(other));
                }))
                continue;
            const auto transit = probes ? probes->Find(world, regiment, goal, gate)
                                        : FindTransit(world, regiment, goal, gate);
            if (!transit || transit->segment != gate)
                continue;
            if (probes && !probes->PassageClear(world, regiment, *transit))
                return false;
            Order order;
            order.recipient = regiment.id;
            order.type = OrderType::MoveTo;
            order.point = goal.position;
            order.facing = goal.yaw;
            order.priority = SiegeAssaultPriority;
            order.pace = MovementPace::Run;
            order.created_tick = order.delivery_tick = world.tick;
            return SubmitOrder(world, order) == Status::Ok;
        }
    }
    return false;
}

std::array<Pose, 4> GateApproachPosts(const MarchFortress &fort, Vec3 gate, const RegimentState &regiment) {
    const auto side = ForSide(fort, gate);
    const float depth = std::max(7.5f, .5f * Footprint(regiment).depth_m + 3.5f);
    gate.z = fort.center.z;
    return {{{gate - side.inward * depth, side.yaw},
             {gate - side.inward * (depth + 2.f), side.yaw},
             {gate - side.inward * (depth + 4.f), side.yaw},
             {gate - side.inward * (depth + 6.f), side.yaw}}};
}

bool GateDefenseThreatened(const World &world, Pose post) {
    const auto outward = Forward(post.yaw);
    return std::ranges::any_of(world.units, [&](const UnitState &unit) {
        const auto offset = unit.pose.position - post.position;
        return unit.alive && IsSiegeAttacker(world, UnitTeam(world, unit)) &&
            std::abs(offset.z) < .25f && Dot(offset, outward) >= -1.f && Length(offset) <= 42.f;
    });
}

bool CourtyardInterception(const Order &order) {
    return order.priority == SiegeAssaultPriority && order.type == OrderType::MoveTo && order.target_unit;
}

bool InterceptingCourtyard(const RegimentState &regiment) {
    return regiment.order && CourtyardInterception(*regiment.order) && LiveOrder(regiment, SiegeAssaultPriority);
}

RegimentId PlanGateDefense(World &world, const std::set<RegimentId> &players,
                           const std::optional<Pose> &post, bool threatened) {
    if (!post || !threatened ||
        std::ranges::any_of(world.regiments, [&](const RegimentState &regiment) {
            return !players.contains(regiment.id) && UsesFortressGateDefense(world, regiment);
        }))
        return {};
    const auto &fort = *world.scenario.fortress;
    const auto outward = Forward(post->yaw);
    const RegimentState *reserve = nullptr;
    float nearest = 32.f;
    const auto &gate = world.scenario.siege_segments[FortressGateSegment(world) - 1].bounds;
    for (const auto &regiment : world.regiments) {
        const auto point = regiment.pose.position;
        if (regiment.team != fort.defending_team || players.contains(regiment.id) ||
            ImmuneToSiegeAI(world, regiment) || FortressAssaultOrdersOverride(world, regiment) ||
            InterceptingCourtyard(regiment) || regiment.melee_engaged ||
            regiment.speed <= 0.f || !FootRegiment(world, regiment) ||
            std::abs(point.z - fort.center.z) > .18f || !InFortressCourtyard(fort, point) ||
            !std::ranges::any_of(regiment.units, [&](UnitId id) { return CanGuardFortressGate(*FindUnit(world, id)); }))
            continue;
        const auto radius = regiment.formation.body_radius_m;
        const auto gate_width = std::abs(Dot(Vec3{gate.max_x - gate.min_x, gate.max_y - gate.min_y, 0.f},
                                             Right(post->yaw)));
        const float distance = Distance(point, post->position);
        if (gate_width <= 2.f * radius + .08f || distance >= nearest)
            continue;
        const auto gate_depth = std::abs(Dot(Vec3{gate.max_x - gate.min_x, gate.max_y - gate.min_y, 0.f}, outward));
        const auto approach = post->position - outward * (gate_depth * .5f + radius + 1.f);
        if (UnitTerrainLimit(world, point, approach, radius) < 1.f)
            continue;
        reserve = &regiment;
        nearest = distance;
    }
    if (!reserve)
        return {};

    Order order;
    order.recipient = reserve->id;
    order.type = OrderType::HoldLine;
    order.priority = SiegeAssaultPriority;
    order.point = post->position;
    order.facing = post->yaw;
    order.created_tick = order.delivery_tick = world.tick;
    return SubmitOrder(world, order) == Status::Ok ? reserve->id : RegimentId{};
}

enum class DefenseCourt { Inner, Outer };

std::optional<DefenseCourt> GroundDefenseCourt(const MarchFortress &fort, Vec3 point) {
    if (std::abs(point.z - fort.center.z) > .18f)
        return {};
    if (InFortressCourtyard(fort, point))
        return DefenseCourt::Inner;
    if (InDaykanOuterCurtain(fort, point, fort.wall_half_thickness))
        return DefenseCourt::Outer;
    return {};
}

bool GroundCourtIntruder(const World &world, const UnitState &unit) {
    if (!unit.alive || unit.time_skiff || !IsSiegeAttacker(world, UnitTeam(world, unit)))
        return false;
    const auto *company = FindRegiment(world, unit.regiment);
    return (!company || company->flight_altitude == FlightAltitude::Ground) &&
        !IsSiegeEquipmentCrew(world, unit.id);
}

auto CourtIntruders(const World &world) {
    const auto &fort = *world.scenario.fortress;
    // Sample occupied ground across the whole enclosure. A company still
    // forming outside can already have men inside. More figures in a file do
    // not multiply the number of approach checks against that occupied area.
    constexpr float SampleSpacingM = 4.f;
    std::array<std::map<std::pair<int, int>, const UnitState *>, 2> intruders;
    for (const auto &unit : world.units) {
        const auto point = unit.pose.position;
        const auto court = GroundDefenseCourt(fort, point);
        if (!court)
            continue;
        auto &samples = intruders[size_t(*court)];
        const auto cell = std::pair{int(std::floor(point.x / SampleSpacingM)),
                                    int(std::floor(point.y / SampleSpacingM))};
        if (!samples.contains(cell) && GroundCourtIntruder(world, unit))
            samples.emplace(cell, &unit);
    }
    return intruders;
}

bool PendingSiegeMove(const World &world, const Order &order) {
    return order.type == OrderType::MoveTo && order.status == OrderStatus::Pending && !order.player_direct &&
        order.priority == SiegeAssaultPriority && (!order.expiry_tick || order.expiry_tick > world.tick);
}

void PlanCourtyardDefense(World &world, const std::set<RegimentId> &players, std::set<RegimentId> &responding) {
    const auto &fort = *world.scenario.fortress;
    const auto intruders = CourtIntruders(world);
    const auto post = FortressGateDefensePost(world);
    const bool gate_threatened = post && GateDefenseThreatened(world, *post);
    const auto new_gate_guard = PlanGateDefense(world, players, post, gate_threatened);
    for (size_t i = 0; i < intruders.size(); ++i) {
        if (intruders[i].empty())
            continue;
        const auto court = DefenseCourt(i);
        const RegimentState *reserve = nullptr;
        const UnitState *intruder = nullptr;
        Pose intercept;
        std::pair<bool, float> best{};
        bool already_responding = false;
        for (const auto &regiment : world.regiments) {
            if (regiment.team != fort.defending_team || regiment.id == new_gate_guard ||
                players.contains(regiment.id) || ImmuneToSiegeAI(world, regiment) ||
                FortressAssaultOrdersOverride(world, regiment) ||
                regiment.fortress_transit || regiment.speed <= 0.f ||
                regiment.flight_altitude != FlightAltitude::Ground ||
                GroundDefenseCourt(fort, regiment.pose.position) != court)
                continue;
            if (world.scenario.rules.tactical_command) {
                const auto pending = std::ranges::find_if(world.pending_orders, [&](const Order &order) {
                    return order.recipient == regiment.id && PendingSiegeMove(world, order);
                });
                if (pending != world.pending_orders.end()) {
                    const auto *target = FindUnit(world, pending->target_unit);
                    if (target && GroundCourtIntruder(world, *target) &&
                        GroundDefenseCourt(fort, target->pose.position) == court) {
                        responding.insert(regiment.id);
                        already_responding = true;
                        break;
                    }
                    continue;
                }
            }
            const auto &order = regiment.order;
            const auto size = Footprint(regiment);
            const auto stand_off = .5f * size.depth_m + .35f;
            if (order && CourtyardInterception(*order) && order->status <= OrderStatus::Completed) {
                const auto *target = FindUnit(world, order->target_unit);
                if (target && GroundCourtIntruder(world, *target) &&
                    GroundDefenseCourt(fort, target->pose.position) == court) {
                    const auto forward = Forward(order->facing.value_or(regiment.pose.yaw));
                    const auto offset = target->pose.position - order->point;
                    const auto along = std::clamp(Dot(forward, offset), 0.f, stand_off);
                    const bool holds_contact = Distance(regiment.pose.position, order->point) < .75f &&
                        Length(offset - forward * along) < 2.f;
                    if (InterceptingCourtyard(regiment) || holds_contact) {
                        responding.insert(regiment.id);
                        already_responding = true;
                        break;
                    }
                }
            }
            const bool gate_guard = UsesFortressGateDefense(world, regiment);
            if ((gate_guard && gate_threatened) || regiment.melee_engaged ||
                !FootRegiment(world, regiment) ||
                !std::ranges::any_of(regiment.units, [&](UnitId id) {
                    const auto &unit = *FindUnit(world, id);
                    return CanGuardFortressGate(unit) && !unit.time_skiff &&
                        GroundDefenseCourt(fort, unit.pose.position) == court;
                }))
                continue;

            const auto start = regiment.pose.position;
            for (const auto &[cell, target] : intruders[i]) {
                // A failed approach can yield to another reserve while local
                // traffic clears. Successful orders stay with their recipient.
                if (order && CourtyardInterception(*order) && order->target_unit == target->id &&
                    order->status >= OrderStatus::Completed && world.tick - order->delivery_tick < 40)
                    continue;
                const auto delta = target->pose.position - start;
                const auto distance = Length(delta);
                const std::pair priority{gate_guard, distance};
                if (reserve && priority >= best)
                    continue;
                const auto direction = distance > .01f ? delta * (1.f / distance) : Forward(regiment.pose.yaw);
                auto point = start + direction * std::max(0.f, distance - stand_off);
                point.z = fort.center.z;
                const Pose goal{point, std::atan2(direction.y, direction.x)};
                if (GroundDefenseCourt(fort, point) != court ||
                    UnitTerrainLimit(world, start, point, regiment.formation.body_radius_m) < 1.f ||
                    !FormationTerrainFits(world, goal, size))
                    continue;
                reserve = &regiment;
                intruder = target;
                intercept = goal;
                best = priority;
            }
        }
        if (!reserve || already_responding)
            continue;
        Order order;
        order.recipient = reserve->id;
        order.type = OrderType::MoveTo;
        order.priority = SiegeAssaultPriority;
        order.point = intercept.position;
        order.target_unit = intruder->id;
        order.facing = intercept.yaw;
        order.pace = MovementPace::Run;
        order.created_tick = order.delivery_tick = world.tick;
        if (SubmitOrder(world, order) == Status::Ok)
            responding.insert(reserve->id);
    }
}

// Inside posts are distinct from the attacker's approach lanes. Pressure is
// measured on the exterior side of the corresponding wall, never across town.
std::vector<SiegePotentialPoint> DefensePosts(const World &world) {
    const auto &fort = *world.scenario.fortress;
    const float scale = fort.wall_half_thickness / .8f;
    std::vector<SiegePotentialPoint> posts;
    std::vector<Vec3> enemies;
    for (const auto &company : world.regiments) {
        if (IsSiegeAttacker(world, company.team) && !company.panic &&
            company.flight_altitude == FlightAltitude::Ground &&
            std::ranges::any_of(company.units, [&](UnitId id) {
                const auto &unit = *FindUnit(world, id);
                return unit.alive && Distance(unit.pose.position, company.pose.position) < 10.f;
            }))
            enemies.push_back(company.pose.position);
    }
    const auto sector = [&](Vec3 wall, Vec3 inward, bool outer, bool gate, bool broken, float contact = 0.f) {
        wall.z = fort.center.z;
        const auto inside = wall + inward * ((gate ? 5.f : 3.5f) * scale);
        float pressure = gate ? 55.f : contact;
        for (auto enemy : enemies) {
            if (Dot(enemy - wall, inward) > .25f || std::abs(enemy.z - wall.z) > .25f ||
                (fort.castle_town && outer == InDaykanOuterCurtain(fort, enemy)))
                continue;
            const auto distance = Distance(enemy, wall);
            pressure = std::max(pressure, gate ? 96.f - 2.f * distance : 80.f - 4.f * distance);
        }
        if (!broken && pressure < 12.f)
            return;
        const auto add = [&](Vec3 post) {
            if (GroundDefenseCourt(fort, post) && UnitTerrainLimit(world, post, post, .25f) >= 1.f)
                posts.push_back({post, gate ? SiegePotentialKind::Gatehouse :
                    broken ? SiegePotentialKind::Breach : SiegePotentialKind::Threat, broken ? 100.f : pressure});
        };
        if (gate && !broken && pressure > 55.f) {
            // Defend the shoulders of an intact gate and keep the passage itself clear.
            const auto shoulder = Vec3{-inward.y, inward.x} * std::max(8.f, 5.5f * scale);
            add(inside + shoulder);
            add(inside - shoulder);
        } else {
            add(inside);
        }
    };
    for (uint32_t id = 1; id <= world.siege_segments.size(); ++id) {
        const auto &part = world.scenario.siege_segments[id - 1];
        const bool outer = part.kind == SiegeSegmentKind::OuterGate;
        auto point = SiegeSegmentAimPoint(world, id);
        const auto side = outer ? ForOuterGate(fort, part.bounds, point) : ForSide(fort, point);
        sector(point, side.inward, outer, part.kind != SiegeSegmentKind::Wall, !SiegeSegmentIntact(world, id));
    }
    if (fort.castle_town) {
        for (const auto &deck : MarchAuxiliaryFortressDecks(fort))
            if (deck.kind == MarchFortressDeckKind::Rampart || deck.kind == MarchFortressDeckKind::SquareTower)
                sector(deck.center * scale, Forward(deck.outward_yaw) * -1.f, true, false, false);
    }
    for (const auto &ladder : world.siege_equipment) {
        if (ladder.kind != SiegeEquipmentKind::Ladder || ladder.phase != SiegeEquipmentPhase::Emplaced ||
            (!ladder.outer_landing && !SiegeSegmentIntact(world, ladder.siege_segment)))
            continue;
        const auto inward = Forward(ladder.pose.yaw);
        const auto landing = ladder.outer_landing.value_or(ladder.pose.position + inward * SiegeExteriorLadderRunM);
        if (!ladder.outer_landing || CanStandOnFortressDeck(world, landing))
            sector(landing, inward, bool(ladder.outer_landing), false, false, 96.f);
    }
    for (const auto &tower : world.siege_towers)
        if (tower.phase == SiegeTowerPhase::Deployed && tower.remaining_hits &&
            CanStandOnFortressDeck(world, tower.landing))
            sector(tower.landing, Forward(tower.pose.yaw), fort.castle_town, false, false, 98.f);
    std::ranges::stable_sort(posts, std::greater{}, &SiegePotentialPoint::value);
    return posts;
}

bool SectorOrder(const RegimentState &company) {
    return company.order && company.order->priority == SiegeAssaultPriority &&
        company.order->type == OrderType::MoveTo && !company.order->target_unit &&
        !company.order->player_direct && company.order->status <= OrderStatus::Completed;
}


void ReinforceSector(World &world, const NavigationService &nav, std::set<RegimentId> &protected_regiments) {
    const auto &fort = *world.scenario.fortress;
    const auto posts = DefensePosts(world);
    const bool tactical = world.scenario.rules.tactical_command;
    struct Candidate {
        const RegimentState *company;
        Pose destination;
        float gain;
    };
    std::vector<Candidate> candidates;
    // One free company per review. Prefer a quiet source sector, without
    // recalling gate guards, active interceptors or a higher-priority relief.
    for (const auto &post : posts) {
        if (post.value < 40.f)
            break;
        if (post.kind == SiegePotentialKind::Gatehouse && post.value < 70.f)
            continue;
        const auto court = GroundDefenseCourt(fort, post.position);
        const size_t first = candidates.size();
        bool covered = false;
        for (const auto &company : world.regiments) {
            const auto start = company.pose.position;
            if (company.team != fort.defending_team || GroundDefenseCourt(fort, start) != court ||
                company.wall_detachment || company.panic || !FootRegiment(world, company) ||
                !std::ranges::any_of(company.units, [&](UnitId id) { return CanGuardFortressGate(*FindUnit(world, id)); }))
                continue;
            const auto distance = Distance(start, post.position);
            const bool relief = SectorOrder(company);
            const auto pending = tactical ? std::ranges::find_if(world.pending_orders, [&](const Order &order) {
                return order.recipient == company.id && PendingSiegeMove(world, order);
            }) : world.pending_orders.end();
            const auto moving_to = pending != world.pending_orders.end() ? std::optional{pending->point} :
                relief ? std::optional{company.order->point} : std::nullopt;
            if ((distance < 7.f && (!tactical || !moving_to)) ||
                (moving_to && Distance(*moving_to, post.position) < 8.f)) {
                covered = true;
                break;
            }
            if (protected_regiments.contains(company.id) || ImmuneToSiegeAI(world, company) ||
                FortressAssaultOrdersOverride(world, company) || UsesFortressGateDefense(world, company) ||
                ((!relief || tactical) && LiveOrder(company, SiegeAssaultPriority)) ||
                pending != world.pending_orders.end() || company.fortress_transit ||
                company.melee_engaged || company.speed <= 0.f ||
                company.flight_altitude != FlightAltitude::Ground || SiegeBowRange(world, company) > 0.f)
                continue;
            float prior = SiegeGroundScore(fort, posts, start, SiegePotentialLayer::Defense);
            if (relief)
                prior = std::max(prior, SiegeGroundScore(fort, posts, company.order->point, SiegePotentialLayer::Defense));
            const float gain = post.value - prior - .55f * distance;
            const auto delta = post.position - start;
            const Pose goal{post.position, std::atan2(delta.y, delta.x)};
            if (gain > 0.f && SiegePostFree(world, company, goal))
                candidates.push_back({&company, goal, gain});
        }
        if (covered)
            candidates.resize(first);
        else
            std::ranges::stable_sort(std::span(candidates).subspan(first), std::greater{}, &Candidate::gain);
    }
    if (tactical)
        std::ranges::stable_sort(candidates, std::greater{}, &Candidate::gain);
    // Rotate the last probe so
    // blocked routes cannot permanently starve later posts or farther reserves.
    for (size_t i = 0; i < std::min<size_t>(3, candidates.size()); ++i) {
        const auto index = i < 2 ? i : 2 + (world.tick / 20) % (candidates.size() - 2);
        const auto &candidate = candidates[index];
        const auto &reserve = *candidate.company;
        if (FindFormationRoute(nav, world, reserve, candidate.destination).status != Status::Ok)
            continue;
        Order order;
        order.recipient = reserve.id;
        order.type = OrderType::MoveTo;
        order.priority = SiegeAssaultPriority;
        order.point = candidate.destination.position;
        order.facing = candidate.destination.yaw;
        order.pace = MovementPace::Run;
        order.created_tick = order.delivery_tick = world.tick;
        if (SubmitOrder(world, order) == Status::Ok)
            protected_regiments.insert(reserve.id);
        return;
    }
}

float AssaultStrength(const MarchFortress &fort, float credit) {
    return std::clamp(47.f + credit * (.8f / std::max(.01f, fort.wall_half_thickness)), 0.f, 100.f);
}

float AssaultDistanceCredit(const MarchFortress &fort, float strength) {
    return (strength - 47.f) * (fort.wall_half_thickness / .8f);
}

struct AssaultEntrance {
    Pose approach;
    uint32_t segment{};
    bool outer{};
};

// Attraction is expressed as a distance credit so a blocked or distant
// objective still loses to a nearer usable approach.
float AssaultPotential(const MarchFortress &fort, const AssaultEntrance &entrance) {
    return AssaultDistanceCredit(fort, entrance.segment ? (entrance.outer ? 99.f : 100.f) : 95.f);
}

std::vector<AssaultEntrance> AssaultEntrances(const World &world, bool authored = false) {
    const auto &fort = *world.scenario.fortress;
    std::vector<AssaultEntrance> entrances;
    float smallest_body = std::numeric_limits<float>::max();
    if (!authored && world.scenario.rules.tactical_command)
        for (const auto &company : world.regiments)
            if (IsSiegeAttacker(world, company.team) && !company.units.empty() && FootRegiment(world, company))
                smallest_body = std::min(smallest_body, company.formation.body_radius_m);
    if (smallest_body == std::numeric_limits<float>::max())
        smallest_body = FormationSpec{}.body_radius_m;
    for (uint32_t id = 1; id <= world.siege_segments.size(); ++id) {
        if (!authored && SiegeSegmentIntact(world, id))
            continue;
        const auto &segment = world.scenario.siege_segments[id - 1];
        const bool outer = segment.kind == SiegeSegmentKind::OuterGate;
        if (outer && !fort.castle_town)
            continue;
        auto point = SiegeSegmentAimPoint(world, id);
        point.z = fort.center.z;
        const auto side = outer ? ForOuterGate(fort, segment.bounds, point) : ForSide(fort, point);
        const auto &box = segment.bounds;
        const Vec3 dimensions{box.max_x - box.min_x, box.max_y - box.min_y};
        const float width = std::abs(Dot(dimensions, side.lateral));
        const auto add_lane = [&](Vec3 center) {
            if (!authored && UsesTacticalBreachLane(world, {.segment = id})) {
                const auto mouth = side.inward * TransitMouth(fort, outer, dimensions * .5f, side.inward,
                                                             smallest_body);
                if (!BreachLaneTerrainClear(world, center - mouth, center + mouth, side.inward, smallest_body))
                    return;
            }
            entrances.push_back({{center, side.yaw}, id, outer});
        };
        if (width >= 4.5f * fort.wall_half_thickness / .8f) {
            const auto offset = side.lateral * (.25f * width);
            add_lane(point - offset);
            add_lane(point + offset);
        } else {
            add_lane(point);
        }
    }
    if (!authored)
        for (const auto &ladder : world.siege_equipment)
            if (ladder.kind == SiegeEquipmentKind::Ladder && ladder.phase == SiegeEquipmentPhase::Emplaced &&
                (ladder.outer_landing || SiegeSegmentIntact(world, ladder.siege_segment)))
                entrances.push_back({ladder.pose, 0, bool(ladder.outer_landing)});
    // The equipment controller issues the support assignment needed to board a tower.
    return entrances;
}

bool AssaultInfantry(const World &world, const RegimentState &regiment) {
    return regiment.speed > 0.f && FootRegiment(world, regiment) &&
        std::ranges::count_if(regiment.units, [&](UnitId id) { return !FindUnit(world, id)->archer; }) * 2 >=
            std::ssize(regiment.units);
}

bool HasEntrance(const MarchFortress &fort, const RegimentState &regiment, const AssaultEntrance &entrance) {
    return entrance.outer == (fort.castle_town && !InDaykanOuterCurtain(fort, regiment.pose.position));
}

float EntranceDistance(const RegimentState &regiment, Vec3 point) {
    const auto offset = point - regiment.pose.position;
    const auto size = Footprint(regiment);
    const auto forward = std::max(0.f, std::abs(Dot(offset, Forward(regiment.pose.yaw))) - .5f * size.depth_m);
    const auto lateral = std::max(0.f, std::abs(Dot(offset, Right(regiment.pose.yaw))) - .5f * size.width_m);
    return std::hypot(forward, lateral);
}

bool NearDaykanEntrance(const MarchFortress &fort, const RegimentState &regiment, const AssaultEntrance &entrance) {
    const float range = 30.f * fort.wall_half_thickness / .8f;
    return Dot(regiment.pose.position - entrance.approach.position, Forward(entrance.approach.yaw)) < 0.f &&
        EntranceDistance(regiment, entrance.approach.position) <= range;
}

constexpr unsigned LadderQueueCapacity = 3;

float EquipmentQueueRange(const MarchFortress &fort, Vec3 point) {
    // Daykan deploys several echelons outside its outer curtain. Its enclosed
    // streets and the smaller fortresses retain local recruitment.
    return fort.castle_town && !GroundDefenseCourt(fort, point) ? 106.f : 48.f;
}

std::optional<size_t> EquipmentApproachOrder(const World &world, std::span<const AssaultEntrance> entrances,
                                             const RegimentState &regiment, const Order &order) {
    if (order.type != OrderType::MoveTo || order.priority != SiegeAssaultPriority ||
        order.pace != MovementPace::Run || order.player_direct || !order.facing ||
        order.status > OrderStatus::Completed || order.delivery_tick > world.tick ||
        (order.expiry_tick && order.expiry_tick <= world.tick) || regiment.units.empty() ||
        regiment.panic || !IsSiegeAttacker(world, regiment.team) ||
        (order.status == OrderStatus::Completed && Distance(regiment.pose.position, order.point) > 2.f))
        return {};

    const auto &fort = *world.scenario.fortress;
    const auto size = Footprint(regiment);
    const auto facing = Forward(*order.facing);
    std::optional<size_t> closest;
    float distance = std::numeric_limits<float>::max();
    for (size_t index = 0; index < entrances.size(); ++index) {
        const auto &entrance = entrances[index];
        if (entrance.segment || !HasEntrance(fort, regiment, entrance) ||
            Distance(regiment.pose.position, entrance.approach.position) >
                EquipmentQueueRange(fort, entrance.approach.position))
            continue;
        const auto axis = Forward(entrance.approach.yaw);
        const auto offset = order.point - entrance.approach.position;
        const auto depth = -Dot(offset, axis) - .5f * size.depth_m;
        if (Dot(facing, axis) < .95f || depth < .5f || depth > 11.5f ||
            std::abs(Dot(offset, Right(entrance.approach.yaw))) > size.width_m + 2.2f)
            continue;
        const float length = Length(offset);
        if (length < distance) {
            closest = index;
            distance = length;
        }
    }
    return closest;
}

bool CanRedirectEquipmentApproach(const World &world, std::span<const AssaultEntrance> entrances,
                                 const RegimentState &regiment) {
    return !regiment.fortress_transit && regiment.order &&
        EquipmentApproachOrder(world, entrances, regiment, *regiment.order).has_value();
}

std::vector<unsigned> EquipmentApproachQueues(const World &world, std::span<const AssaultEntrance> entrances) {
    std::vector<unsigned> queues(entrances.size());
    if (std::ranges::all_of(entrances, [](const auto &entrance) { return entrance.segment != 0; }))
        return queues;
    const auto count = [&](const RegimentState &regiment, const Order &order) {
        if (const auto index = EquipmentApproachOrder(world, entrances, regiment, order))
            ++queues[*index];
    };
    for (const auto &regiment : world.regiments)
        if (regiment.order)
            count(regiment, *regiment.order);
    for (const auto &order : world.pending_orders)
        if (const auto *regiment = FindRegiment(world, order.recipient))
            count(*regiment, order);
    return queues;
}

void CommitAssaultWaves(const World &world, std::span<RegimentState *> attackers,
                        std::span<const AssaultEntrance> entrances) {
    const auto &fort = *world.scenario.fortress;
    std::vector<std::pair<float, RegimentState *>> available;
    size_t strength = 0;
    for (auto *regiment : attackers) {
        if (!AssaultInfantry(world, *regiment) || regiment->siege_assault_release ||
            InFortressCourtyard(fort, regiment->pose.position))
            continue;
        float distance = std::numeric_limits<float>::max();
        for (const auto &entrance : entrances)
            if (HasEntrance(fort, *regiment, entrance))
                distance = std::min(distance, Distance(regiment->pose.position, entrance.approach.position) -
                                              AssaultPotential(fort, entrance));
        if (distance < std::numeric_limits<float>::max()) {
            available.emplace_back(distance, regiment);
            strength += regiment->units.size();
        }
    }
    std::ranges::sort(available, {}, [](const auto &entry) { return std::pair{entry.first, entry.second->id}; });
    const auto waves = available.size() >= 5 || (available.size() >= 3 && strength >= 90) ? 3u : 2u;
    constexpr Tick spacing = 80;
    for (size_t index = 0; index < available.size(); ++index) {
        const auto delay = spacing * (index * waves / available.size());
        available[index].second->siege_assault_release = std::min(world.tick, UINT64_MAX - delay) + delay;
    }
}

bool SiegePostFree(const World &world, const RegimentState &regiment, Pose post, RegimentId departing) {
    const auto size = Footprint(regiment);
    auto overlaps = [&](const RegimentState &other, Pose pose) {
        return other.id != regiment.id && other.id != departing && !other.units.empty() &&
            RectanglesOverlap(post, size, pose, Footprint(other));
    };
    auto occupied_order = [&](const Order &order) {
        const auto *other = FindRegiment(world, order.recipient);
        return other && (order.type == OrderType::MoveTo || IsHolding(order.type)) &&
            order.status <= OrderStatus::Active &&
            overlaps(*other, {order.point, order.facing.value_or(other->pose.yaw)});
    };
    return FormationTerrainFits(world, post, size) &&
        std::ranges::none_of(world.regiments, [&](const RegimentState &other) {
            return overlaps(other, other.pose) || (other.order && occupied_order(*other.order));
        }) && std::ranges::none_of(world.pending_orders, occupied_order);
}

std::array<Pose, 9> AssaultApproachPosts(const RegimentState &regiment, const AssaultEntrance &entrance) {
    const auto axis = Forward(entrance.approach.yaw);
    const auto lateral = Right(entrance.approach.yaw);
    const auto size = Footprint(regiment);
    const auto shoulder = size.width_m + .7f;
    const float stand_off = entrance.segment ? std::max(7.5f, .5f * size.depth_m + 4.f) : .5f * size.depth_m + 2.f;
    std::array<Pose, 9> posts{};
    size_t index = 0;
    for (const float back : {0.f, 4.f, 8.f})
        for (const float flank : {0.f, -shoulder, shoulder})
            posts[index++] = {entrance.approach.position - axis * (stand_off + back) + lateral * flank,
                              entrance.approach.yaw};
    return posts;
}

bool OrderAssaultApproach(World &world, const RegimentState &regiment, Pose post) {
    // At the approach post, the boarding controller takes over individual files.
    if (Distance(regiment.pose.position, post.position) < .75f)
        return true;
    Order order;
    order.recipient = regiment.id;
    order.type = OrderType::MoveTo;
    order.point = post.position;
    order.facing = post.yaw;
    order.priority = SiegeAssaultPriority;
    order.pace = MovementPace::Run;
    order.created_tick = order.delivery_tick = world.tick;
    return SubmitOrder(world, order) == Status::Ok;
}

bool AssignApproach(World &world, const NavigationService &nav, const RegimentState &regiment,
                    const AssaultEntrance &entrance, bool entry_busy) {
    const auto posts = AssaultApproachPosts(regiment, entrance);
    for (const auto post : std::span(posts).subspan(entry_busy ? 1 : 0))
        if (SiegePostFree(world, regiment, post) &&
            (!entrance.segment || UnitTerrainLimit(world, post.position, entrance.approach.position,
                                                   regiment.formation.body_radius_m) >= 1.f) &&
            FindFormationRoute(nav, world, regiment, post).status == Status::Ok)
            return OrderAssaultApproach(world, regiment, post);
    return false;
}

struct EquipmentRelief {
    Pose peak;
    float strength;
    RegimentId owner;
    const SiegeEquipmentState *device{};
    const SiegeTowerState *tower{};
};

std::vector<EquipmentRelief> EquipmentReliefs(const World &world) {
    std::vector<EquipmentRelief> reliefs;
    for (const auto &device : world.siege_equipment) {
        if (device.phase == SiegeEquipmentPhase::Parked && !device.crew_regiment) {
            reliefs.push_back({device.pose, 90.f, {}, &device});
        } else if (device.crew_regiment && device.phase != SiegeEquipmentPhase::Parked &&
                   device.phase != SiegeEquipmentPhase::Emplaced && device.phase != SiegeEquipmentPhase::Withdrawing &&
                   (!device.siege_segment || SiegeSegmentIntact(world, device.siege_segment))) {
            reliefs.push_back({device.pose, device.kind == SiegeEquipmentKind::Ram ? 96.f : 93.f,
                               device.crew_regiment});
        }
    }
    for (const auto &tower : world.siege_towers)
        if (tower.phase != SiegeTowerPhase::Destroyed && CanStandOnFortressDeck(world, tower.landing))
            reliefs.push_back({tower.pose, tower.phase == SiegeTowerPhase::Deployed ? 98.f : 96.f,
                               tower.regiment, nullptr, &tower});
    return reliefs;
}

bool CanFollowEquipment(const World &world, const RegimentState &regiment, const EquipmentRelief &relief,
                        const std::set<RegimentId> &players, bool recruit) {
    const auto &fort = *world.scenario.fortress;
    const auto point = relief.peak.position;
    const auto start = regiment.pose.position;
    if (regiment.id == relief.owner || std::abs(point.z - start.z) > .25f ||
        Dot(start - point, Forward(relief.peak.yaw)) > .5f ||
        GroundDefenseCourt(fort, start) != GroundDefenseCourt(fort, point) ||
        Distance(start, point) > EquipmentQueueRange(fort, point))
        return false;
    if (relief.owner)
        return true;
    return recruit && (relief.device ? CanStageForSiegeEquipment(world, regiment, *relief.device, players) :
        CanStageForSiegeTower(world, regiment, *relief.tower, players));
}

std::array<Pose, 6> EquipmentRecruitPosts(const RegimentState &regiment, Pose peak) {
    const auto size = Footprint(regiment);
    const auto back = peak.position - Forward(peak.yaw) * (.5f * size.depth_m + 4.f);
    const auto flank = Right(peak.yaw) * (size.width_m + .7f);
    const auto rear = back - Forward(peak.yaw) * (size.depth_m + 2.f);
    return {{{back, peak.yaw}, {back - flank, peak.yaw}, {back + flank, peak.yaw},
             {rear, peak.yaw}, {rear - flank, peak.yaw}, {rear + flank, peak.yaw}}};
}

bool AttractedToEquipment(const RegimentState &regiment, const Order &order, const EquipmentRelief &relief) {
    if (order.priority != SiegeStagePriority || order.status > OrderStatus::Completed || order.player_direct ||
        (order.type != OrderType::MoveTo && order.type != OrderType::HoldLine) || !order.facing ||
        Dot(Forward(*order.facing), Forward(relief.peak.yaw)) < .95f ||
        (order.status == OrderStatus::Completed && Distance(regiment.pose.position, order.point) > 2.f))
        return false;
    const auto posts = EquipmentRecruitPosts(regiment, relief.peak);
    const auto queue = relief.owner ? std::span(posts).subspan(1) : std::span(posts).first(3);
    return std::ranges::any_of(queue, [&](Pose post) {
        // Keep marching while the escorted equipment moves a few metres.
        return Distance(order.point, post.position) <= (relief.owner ? 4.f : 1.f);
    });
}

bool StageForSiegeEquipment(World &world, const NavigationService &nav, const RegimentState &regiment,
                           std::span<const AssaultEntrance> entrances, std::span<const EquipmentRelief> reliefs,
                           const std::set<RegimentId> &players, bool recruit, unsigned &route_probes) {
    if (reliefs.empty() || regiment.melee_engaged || regiment.fortress_transit || !AssaultInfantry(world, regiment) ||
        FortressAssaultOrdersOverride(world, regiment) || LiveOrder(regiment, SiegeAssaultPriority))
        return false;
    const auto &fort = *world.scenario.fortress;
    const auto position = regiment.pose.position;
    const bool plan_tick = world.tick <= 1 || world.tick % 10 == regiment.id.value % 10;
    if (!plan_tick && (!regiment.order || regiment.order->priority != SiegeStagePriority))
        return false;
    if (std::ranges::any_of(world.pending_orders, [&](const Order &order) {
            return order.recipient == regiment.id && order.priority >= SiegeStagePriority;
        }))
        return true;

    float best_entrance = std::numeric_limits<float>::max();
    for (const auto &entrance : entrances)
        if (HasEntrance(fort, regiment, entrance))
            best_entrance = std::min(best_entrance, Distance(position, entrance.approach.position) -
                                                  AssaultPotential(fort, entrance));

    std::vector<std::pair<float, const EquipmentRelief *>> peaks;
    for (const auto &relief : reliefs) {
        const float cost = Distance(position, relief.peak.position) - AssaultDistanceCredit(fort, relief.strength);
        if (cost < best_entrance && CanFollowEquipment(world, regiment, relief, players, recruit) &&
            (plan_tick || AttractedToEquipment(regiment, *regiment.order, relief)))
            peaks.emplace_back(cost, &relief);
    }
    std::ranges::stable_sort(peaks, {}, &std::pair<float, const EquipmentRelief *>::first);

    const bool stalled = StalledSiegeStage(regiment, world.tick);
    EquipmentApproachNavigation limited(nav);
    for (const auto &[cost, relief] : peaks) {
        if (!stalled && regiment.order && AttractedToEquipment(regiment, *regiment.order, *relief))
            return true;
        if (!plan_tick)
            continue;
        const auto queued = [&](const RegimentState &company, const Order &order) {
            return company.id != regiment.id && company.team == regiment.team && !company.units.empty() &&
                !company.panic && AttractedToEquipment(company, order, *relief);
        };
        const auto capacity = relief->owner ? 2 : 1;
        const auto active = std::ranges::count_if(world.regiments, [&](const RegimentState &company) {
            return company.order && queued(company, *company.order);
        });
        const auto pending = std::ranges::count_if(world.pending_orders, [&](const Order &order) {
            const auto *company = FindRegiment(world, order.recipient);
            return company && queued(*company, order);
        });
        if (active + pending >= capacity)
            continue;
        const auto posts = EquipmentRecruitPosts(regiment, relief->peak);
        const auto queue = relief->owner ? std::span(posts).subspan(1) : std::span(posts).first(3);
        for (const auto post : queue) {
            if ((stalled && post.position == regiment.order->point) ||
                GroundDefenseCourt(fort, post.position) != GroundDefenseCourt(fort, position) ||
                !SiegePostFree(world, regiment, post) ||
                UnitTerrainLimit(world, post.position, relief->peak.position, regiment.formation.body_radius_m) < 1.f)
                continue;
            if (FindFormationRoute(FlatNavigationService{}, world, regiment, post).status != Status::Ok) {
                if (!route_probes)
                    continue;
                --route_probes;
                if (FindFormationRoute(limited, world, regiment, post).status != Status::Ok)
                    continue;
            }
            StageRegiment(world, regiment, post.position, post.yaw);
            return true;
        }
    }
    return false;
}

bool StageRearDaykanCompany(World &world, const NavigationService &nav, const RegimentState &regiment,
                            std::span<const AssaultEntrance> entrances, std::span<const EquipmentRelief> reliefs,
                            std::span<const unsigned> equipment_queues, const std::set<RegimentId> &players,
                            unsigned &route_probes) {
    const auto &fort = *world.scenario.fortress;
    const auto start = regiment.pose.position;
    if (!fort.castle_town || InDaykanOuterCurtain(fort, start) || regiment.melee_engaged ||
        regiment.fortress_transit || !AssaultInfantry(world, regiment) || LiveOrder(regiment, SiegeAssaultPriority))
        return false;
    const bool feeder = regiment.order && regiment.order->priority == SiegeStagePriority &&
        regiment.order->pace == MovementPace::March;
    const bool marching = feeder && regiment.order->type == OrderType::MoveTo && LiveOrder(regiment, SiegeStagePriority);
    const bool holding = feeder && regiment.order->type == OrderType::HoldLine && LiveOrder(regiment, SiegeStagePriority);
    const bool stalled = StalledSiegeStage(regiment, world.tick);
    if (marching && !stalled)
        return true;
    const bool staged = feeder && regiment.order->type == OrderType::MoveTo &&
        regiment.order->status == OrderStatus::Completed &&
        Distance(start, regiment.order->point) <= 2.f;
    if (std::ranges::any_of(world.pending_orders, [&](const Order &order) {
            return order.recipient == regiment.id && order.priority >= SiegeStagePriority;
        }))
        return true;

    const auto issue = [&](Pose post, OrderType type) {
        Order order;
        order.recipient = regiment.id;
        order.type = type;
        order.point = post.position;
        order.facing = post.yaw;
        order.priority = SiegeStagePriority;
        order.pace = MovementPace::March;
        order.created_tick = order.delivery_tick = world.tick;
        return SubmitOrder(world, order) == Status::Ok;
    };
    const auto wait = [&] {
        // Keep the accepted feeder post until the next clear stage opens.
        // A completed march alone leaves the company free to take a routine order.
        return holding || marching || (staged && issue(regiment.pose, OrderType::HoldLine));
    };
    if (world.tick > 1 && world.tick % 10 != regiment.id.value % 10)
        return wait();

    std::vector<std::pair<float, Pose>> objectives;
    const auto look = [&](Pose peak, float credit) {
        const auto offset = peak.position - start;
        const auto distance = Length(offset);
        if (distance <= 120.f && Dot(offset, Forward(peak.yaw)) > 0.f)
            objectives.emplace_back(distance - credit, peak);
    };
    for (size_t index = 0; index < entrances.size(); ++index) {
        const auto &entrance = entrances[index];
        if (entrance.outer && (entrance.segment || equipment_queues[index] < LadderQueueCapacity))
            look(entrance.approach, AssaultPotential(fort, entrance));
    }
    for (const auto &relief : reliefs)
        if (CanFollowEquipment(world, regiment, relief, players, true))
            look(relief.peak, AssaultDistanceCredit(fort, relief.strength));
    std::ranges::stable_sort(objectives, {}, &std::pair<float, Pose>::first);
    const auto size = Footprint(regiment);
    const float shoulder = std::max(5.f, .5f * size.width_m + 1.f);
    constexpr float LegLength = 24.f;
    constexpr float MinimumProgress = 1.f;
    constexpr size_t MaxObjectives = 3;

    // Try shorter legs and clearance perpendicular to the actual heading so
    // a company marching along the curtain can go around the ranks ahead.
    // Exhaust the direct options before spending any of the grid search budget.
    std::vector<Pose> blocked_routes;
    std::vector<std::pair<Pose, Pose>> clearance_legs;
    for (size_t index = 0; index < std::min(MaxObjectives, objectives.size()); ++index) {
        const auto &objective = objectives[index].second;
        const auto axis = Forward(objective.yaw);
        const auto lateral = Right(objective.yaw);
        const auto offset = objective.position - start;
        // Leave the last approach to the entrance controllers. A flank company at
        // that depth can still march along the curtain toward the objective.
        const float advance = std::max(0.f, Dot(offset, axis) - 26.f - .5f * size.depth_m);
        const float flank = Dot(offset, lateral);
        const auto lead = axis * advance + lateral * (std::abs(flank) > shoulder ? flank : 0.f);
        const float remaining = Length(lead);
        if (remaining < 4.f) {
            if (index == 0)
                return wait();
            continue;
        }
        const auto direction = lead * (1.f / remaining);
        const auto leg = direction * std::min(remaining, LegLength);
        const Vec3 perpendicular{-direction.y, direction.x, 0.f};
        const auto clearance = perpendicular * (Dot(perpendicular, offset) > 0.f ? 1.f : -1.f);
        const auto distance = Length(offset);
        for (const auto fraction : {1.f, .67f, .33f, .17f}) {
            for (const auto shift : {0.f, shoulder, -shoulder, 2.f * shoulder, -2.f * shoulder}) {
                const auto travel = leg * fraction + clearance * shift;
                const auto length = Length(travel);
                if (length < 4.f)
                    continue;
                const Pose post{start + travel * std::min(1.f, LegLength / length), objective.yaw};
                if (Distance(post.position, objective.position) > distance - MinimumProgress ||
                    (stalled && Distance(post.position, regiment.order->point) < 1.f) ||
                    InDaykanOuterCurtain(fort, post.position) || !SiegePostFree(world, regiment, post))
                    continue;
                if (FindFormationRoute(FlatNavigationService{}, world, regiment, post).status == Status::Ok) {
                    if (issue(post, OrderType::MoveTo))
                        return true;
                } else if (std::ranges::find(blocked_routes, post) == blocked_routes.end()) {
                    blocked_routes.push_back(post);
                }
            }
        }
        if (std::abs(Dot(direction, lateral)) > .85f) {
            const auto onward = lateral * std::clamp(flank, -LegLength, LegLength);
            for (const auto reach : {std::min(size.depth_m + 2.f, LegLength), LegLength})
                for (const auto sign : {1.f, -1.f}) {
                    const Pose post{start + axis * (reach * sign), objective.yaw};
                    const Pose next{post.position + onward, post.yaw};
                    if (Dot(objective.position - post.position, axis) > 0.f &&
                        Distance(next.position, objective.position) <= distance - MinimumProgress)
                        clearance_legs.emplace_back(post, next);
                }
        }
    }

    // A long company close to the ranks ahead must clear their depth before
    // it can move along the curtain. Only take that leg when it opens forward travel.
    for (const auto &[post, next] : clearance_legs) {
        if (InDaykanOuterCurtain(fort, post.position) || InDaykanOuterCurtain(fort, next.position) ||
            (stalled && Distance(post.position, regiment.order->point) < 1.f) ||
            !SiegePostFree(world, regiment, post) || !SiegePostFree(world, regiment, next) ||
            FindFormationRoute(FlatNavigationService{}, world, regiment, post).status != Status::Ok)
            continue;
        auto shifted = regiment;
        shifted.pose = post;
        if (FindFormationRoute(FlatNavigationService{}, world, shifted, next).status == Status::Ok &&
            issue(post, OrderType::MoveTo))
            return true;
    }
    if (route_probes && !blocked_routes.empty()) {
        --route_probes;
        const auto retry = world.tick / 10 + regiment.id.value;
        const auto post = blocked_routes[retry % blocked_routes.size()];
        if (FindFormationRoute(EquipmentApproachNavigation(nav), world, regiment, post).status == Status::Ok &&
            issue(post, OrderType::MoveTo))
            return true;
    }
    return wait();
}

struct EquipmentApproachPost {
    size_t entrance;
    Pose post;
};

std::optional<EquipmentApproachPost> NextEquipmentApproach(const World &world, const RegimentState &regiment,
    std::span<const AssaultEntrance> entrances, std::span<const std::pair<float, size_t>> ranked,
    std::span<const unsigned> queues, std::optional<size_t> settled, Tick retry) {
    std::vector<EquipmentApproachPost> candidates;
    for (const auto &[distance, index] : ranked) {
        if (settled == index)
            break;
        if (entrances[index].segment || queues[index] >= LadderQueueCapacity)
            continue;
        const auto posts = AssaultApproachPosts(regiment, entrances[index]);
        for (const auto post : std::span(posts).subspan(queues[index] ? 1 : 0))
            candidates.push_back({index, post});
    }
    if (candidates.empty())
        return {};
    // Give each post a turn, including posts at different ladders. Most
    // occupied posts are discarded before a grid search is needed.
    const auto start = retry % candidates.size();
    for (size_t step = 0; step < candidates.size(); ++step) {
        const auto &candidate = candidates[(start + step) % candidates.size()];
        if (SiegePostFree(world, regiment, candidate.post))
            return candidate;
    }
    return {};
}

bool StageDaykanApproach(World &world, const NavigationService &nav, const RegimentState &regiment,
                         const AssaultEntrance &entrance, bool busy, bool &tried_route) {
    const auto &fort = *world.scenario.fortress;
    const auto axis = Forward(entrance.approach.yaw);
    const auto lateral = Right(entrance.approach.yaw);
    const auto size = Footprint(regiment);
    const float scale = fort.wall_half_thickness / .8f;
    const float stand_off = std::max(7.5f * scale, .5f * size.depth_m + 4.f * scale);
    const float shoulder = size.width_m + .7f;
    const float wing = shoulder + std::max(4.f * scale, .5f * size.width_m);
    const auto retreat_step = std::max(4.f * scale, size.depth_m + 1.f);
    const std::array retreats{0.f, retreat_step, 2.f * retreat_step, 3.f * retreat_step};
    const std::array flanks{0.f, -shoulder, shoulder, -wing, wing};
    const bool waiting = regiment.order && regiment.order->priority == SiegeStagePriority;
    if (waiting && regiment.order->status <= OrderStatus::Completed && regiment.order->facing &&
        Dot(Forward(*regiment.order->facing), axis) > .99f) {
        const auto offset = regiment.order->point - entrance.approach.position;
        const float depth = -Dot(offset, axis);
        const float lane = Dot(offset, lateral);
        const bool assigned_post = std::ranges::any_of(retreats, [&](float retreat) {
            return std::abs(depth - stand_off - retreat) < .25f;
        }) && std::ranges::any_of(flanks, [&](float flank) {
            return std::abs(lane - flank) < .25f;
        });
        if (assigned_post &&
            (busy || (LiveOrder(regiment, SiegeStagePriority) && regiment.order->type == OrderType::MoveTo) ||
             (NearDaykanEntrance(fort, regiment, entrance) &&
              UnitTerrainLimit(world, regiment.order->point, entrance.approach.position,
                               regiment.formation.body_radius_m) >= 1.f)))
            return true;
    }

    const bool retry = waiting && regiment.order->status == OrderStatus::Failed;
    if (retry ? world.tick % 20 != regiment.id.value % 20 : world.tick % 10 != 0)
        return false;
    const auto mouth = entrance.approach.position - axis * (fort.wall_half_thickness + scale);
    std::array<Pose, retreats.size() * flanks.size()> posts{};
    size_t count = 0;
    std::optional<Pose> previous;
    for (size_t index = busy ? 1 : 0; index < posts.size(); ++index) {
        const Pose post{entrance.approach.position - axis * (stand_off + retreats[index / flanks.size()]) +
                            lateral * flanks[index % flanks.size()], entrance.approach.yaw};
        if (InFortressCourtyard(fort, post.position) ||
            entrance.outer == InDaykanOuterCurtain(fort, post.position) ||
            !SiegePostFree(world, regiment, post) ||
            UnitTerrainLimit(world, post.position, mouth, regiment.formation.body_radius_m) < 1.f)
            continue;
        if (retry && post.position == regiment.order->point) {
            previous = post;
            continue;
        }
        posts[count++] = post;
    }
    if (count == 0 && previous)
        posts[count++] = *previous;
    if (count == 0)
        return false;

    // Prefer the front post on alternating planning ticks and give every
    // fitting post a turn, including those past an unreachable front post.
    const auto round = world.tick / 10;
    const size_t next = retry ? world.tick / 20 % count : (round % 2 ? round / 2 % count : 0);
    const auto post = posts[next];
    // Validate a straight route with the formation sweep before using the grid.
    if (Distance(regiment.pose.position, post.position) >= .75f &&
        FindFormationRoute(FlatNavigationService{}, world, regiment, post).status != Status::Ok) {
        if (tried_route)
            return false;
        tried_route = true;
        if (FindFormationRoute(EquipmentApproachNavigation(nav), world, regiment, post).status != Status::Ok)
            return false;
    }
    StageRegiment(world, regiment, post.position, post.yaw);
    return true;
}

bool AdvanceAssaultWave(World &world, const NavigationService &nav, RegimentState &regiment,
                        std::span<const AssaultEntrance> entrances, std::set<uint32_t> &occupied,
                        std::vector<unsigned> &equipment_queues, AssaultProbes *daykan_probes) {
    if (!regiment.siege_assault_release || !AssaultInfantry(world, regiment))
        return false;
    if (world.tick < *regiment.siege_assault_release)
        return false; // The following echelon keeps its original staging post.
    const auto &fort = *world.scenario.fortress;
    constexpr Tick PlanInterval = 10;
    const bool plan_tick = world.tick % PlanInterval == 0;
    // Keep the first wave check and the shared breach cadence. Stagger the
    // later equipment approach searches, mixing IDs separated by a full period.
    const auto phase = (regiment.id.value / PlanInterval + regiment.id.value % PlanInterval) % PlanInterval;
    const bool repeat_approach = daykan_probes && world.tick - *regiment.siege_assault_release >= PlanInterval;
    const bool approach_tick = repeat_approach ? world.tick % PlanInterval == phase : plan_tick;
    const bool stage_retry_tick = daykan_probes && world.tick % 20 == regiment.id.value % 20;
    const auto has_entrance = [&](const AssaultEntrance &entrance) { return HasEntrance(fort, regiment, entrance); };
    const bool live_assault = LiveOrder(regiment, SiegeAssaultPriority);
    if (regiment.melee_engaged ||
        (live_assault && (!daykan_probes || !plan_tick || !CanRedirectEquipmentApproach(world, entrances, regiment))) ||
        (!plan_tick && !approach_tick && !stage_retry_tick))
        return std::ranges::any_of(entrances, has_entrance);
    if (entrances.empty())
        return false;
    // Daykan can reach this path between the shared planning ticks.
    if (equipment_queues.empty())
        equipment_queues = EquipmentApproachQueues(world, entrances);

    const auto settled = regiment.order && regiment.order->status == OrderStatus::Completed ?
        EquipmentApproachOrder(world, entrances, regiment, *regiment.order) : std::nullopt;
    // A company at a completed approach without an active entrance can leave
    // on the shared planning tick, including companies at old tower posts.
    const bool stale_approach = plan_tick && !settled && regiment.order &&
        regiment.order->status == OrderStatus::Completed && regiment.order->type == OrderType::MoveTo &&
        regiment.order->priority == SiegeAssaultPriority && regiment.order->pace == MovementPace::Run &&
        !regiment.order->player_direct;
    const auto leave_queue = [&] {
        if (settled && equipment_queues[*settled])
            --equipment_queues[*settled];
    };
    const auto busy = [&](uint32_t segment) {
        return occupied.contains(segment) || (daykan_probes && daykan_probes->Blocked(segment, regiment));
    };
    std::vector<std::pair<float, size_t>> near;
    bool has_portal = false;
    for (size_t index = 0; index < entrances.size(); ++index) {
        const auto &entrance = entrances[index];
        if (!has_entrance(entrance))
            continue;
        has_portal |= entrance.segment != 0;
        // A ladder boards one file at a time. Divert a later wave when taking
        // an alternate route costs less than waiting for its lead company.
        unsigned waiting = equipment_queues[index];
        if (settled == index && waiting)
            --waiting;
        const float congestion = entrance.segment ? (busy(entrance.segment) ? 14.f : 0.f) :
            14.f * float(std::min(waiting, 3u));
        near.emplace_back(Distance(regiment.pose.position, entrance.approach.position) + congestion -
                          AssaultPotential(fort, entrance), index);
    }
    if (near.empty())
        return false;
    const auto ready_portal = [&](const AssaultEntrance &entrance) {
        return entrance.segment && !busy(entrance.segment) &&
            (!daykan_probes || (plan_tick && daykan_probes->remaining && NearDaykanEntrance(fort, regiment, entrance)));
    };
    // A clear opening moves more files than an emplaced ladder. Test it
    // before keeping a company at, or sending it back toward, ladder posts.
    std::ranges::sort(near, {}, [&](const auto &candidate) {
        return std::pair{!(daykan_probes && ready_portal(entrances[candidate.second])), candidate};
    });
    const auto equipment_approach = daykan_probes && !live_assault && (approach_tick || stale_approach)
        ? NextEquipmentApproach(world, regiment, entrances, near, equipment_queues, settled,
                                (world.tick - *regiment.siege_assault_release) / PlanInterval)
        : std::nullopt;
    for (const auto &candidate : near) {
        const auto index = candidate.second;
        if (settled == index)
            return true;
        const auto &entrance = entrances[index];
        const auto segment = entrance.segment;
        if (ready_portal(entrance)) {
            const auto &spec = world.scenario.siege_segments[segment - 1];
            const auto center = SiegeSegmentAimPoint(world, segment);
            const bool entered = entrance.outer
                ? BeginOuterIngress(world, regiment, segment, ForOuterGate(fort, spec.bounds, center),
                                    daykan_probes)
                : BeginIngress(world, regiment, occupied,
                    spec.kind == SiegeSegmentKind::Gate ? std::optional{center} : std::nullopt,
                    spec.kind == SiegeSegmentKind::Wall ? segment : 0, daykan_probes);
            if (entered) {
                occupied.insert(segment);
                leave_queue();
                return true;
            }
        }
        const auto assign = [&] {
            if (!daykan_probes)
                return (segment || equipment_queues[index] < LadderQueueCapacity) &&
                    (approach_tick || stale_approach) && AssignApproach(world, nav, regiment, entrance,
                    segment ? busy(segment) : equipment_queues[index] != 0);
            return equipment_approach && equipment_approach->entrance == index &&
                FindFormationRoute(EquipmentApproachNavigation(nav), world, regiment,
                                   equipment_approach->post).status == Status::Ok &&
                OrderAssaultApproach(world, regiment, equipment_approach->post);
        };
        if (assign()) {
            leave_queue();
            if (!segment && Distance(regiment.pose.position, entrance.approach.position) <=
                                EquipmentQueueRange(fort, entrance.approach.position))
                ++equipment_queues[index];
            return true;
        }
    }
    if (live_assault)
        return true;
    if (!daykan_probes)
        return false;
    if (!has_portal)
        return !approach_tick && !stage_retry_tick;
    if (regiment.order && regiment.order->priority == SiegeStagePriority && regiment.order->status == OrderStatus::Failed) {
        std::erase_if(near, [&](const auto &candidate) { return !entrances[candidate.second].segment; });
        const auto next = (world.tick / 20 + regiment.id.value) % near.size();
        std::rotate(near.begin(), near.begin() + next, near.end());
    }
    bool tried_stage_route = false;
    for (size_t step = 0; step < near.size(); ++step) {
        const auto &entrance = entrances[near[step].second];
        if (entrance.segment &&
            StageDaykanApproach(world, nav, regiment, entrance, busy(entrance.segment), tried_stage_route))
            break;
    }
    return true;
}

const AssaultEntrance *IngressBerthEntrance(const MarchFortress &fort, const RegimentState &company, Pose goal,
                                            std::span<const AssaultEntrance> authored) {
    const auto along = Forward(goal.yaw);
    const auto side = Right(goal.yaw);
    const AssaultEntrance *best = nullptr;
    float depth = std::numeric_limits<float>::max();
    for (const auto &entrance : authored) {
        if (!HasEntrance(fort, company, entrance) || Dot(Forward(entrance.approach.yaw), along) < .999f)
            continue;
        const auto offset = goal.position - entrance.approach.position;
        const auto advance = Dot(offset, along);
        if (advance <= 0.f || advance >= depth || std::abs(Dot(offset, side)) > .05f)
            continue;
        best = &entrance;
        depth = advance;
    }
    return best;
}

std::optional<FortressTransit> FindSiegeOrderTransit(const World &world, const RegimentState &company, Pose goal,
                                                     std::span<const AssaultEntrance> authored,
                                                     bool *blocked = nullptr) {
    // Assault berths lie on the selected entrance's axis. Use the immutable
    // authored mouths so another gate opening cannot redirect an issued order.
    if (const auto *portal = IngressBerthEntrance(*world.scenario.fortress, company, goal, authored))
        return FindTransit(world, company, goal, portal->segment, blocked, portal->approach.position);
    return FindTransit(world, company, goal, 0, blocked);
}

std::vector<SiegePassageReservation> CollectSiegePassages(const World &world) {
    std::vector<SiegePassageReservation> passes;
    for (const auto &company : world.regiments)
        if (!company.units.empty() && company.fortress_transit)
            passes.push_back({company.id, company.team, *company.fortress_transit,
                              company.formation.body_radius_m, Footprint(company)});
    const auto authored = AssaultEntrances(world, true);
    for (const auto &order : world.pending_orders) {
        if (!PendingSiegeMove(world, order) ||
            std::ranges::find(passes, order.recipient, &SiegePassageReservation::regiment) != passes.end())
            continue;
        const auto *company = FindRegiment(world, order.recipient);
        if (!company || company->units.empty() || FortressAssaultOrdersOverride(world, *company))
            continue;
        const Pose goal{order.point, order.facing.value_or(company->pose.yaw)};
        const auto path = FindSiegeOrderTransit(world, *company, goal, authored);
        if (path)
            passes.push_back({company->id, company->team, *path, company->formation.body_radius_m,
                              Footprint(*company), true});
    }
    return passes;
}

std::set<RegimentId> PlanTacticalPassages(World &world, std::span<RegimentState *> attackers,
                                         std::span<const AssaultEntrance> entrances, std::set<uint32_t> &claimed) {
    std::set<RegimentId> committed;
    for (const auto &order : world.pending_orders)
        if (order.status == OrderStatus::Pending && order.priority >= SiegeStagePriority &&
            (!order.expiry_tick || order.expiry_tick > world.tick))
            committed.insert(order.recipient);
    if (world.tick % 10 != 0 ||
        std::ranges::none_of(entrances, [](const auto &entrance) { return entrance.segment != 0; }))
        return committed;

    const auto &fort = *world.scenario.fortress;
    const auto passes = CollectSiegePassages(world);
    const auto authored = AssaultEntrances(world, true);
    std::vector<SiegePassageProposal> proposals;
    for (const auto *company : attackers) {
        if (committed.contains(company->id) || company->fortress_transit || company->melee_engaged ||
            !AssaultInfantry(world, *company) || company->flight_altitude != FlightAltitude::Ground ||
            SiegeBowRange(world, *company) > 0.f || InFortressCourtyard(fort, company->pose.position) ||
            (company->siege_assault_release && world.tick < *company->siege_assault_release) ||
            (LiveOrder(*company, SiegeAssaultPriority) &&
             !CanRedirectEquipmentApproach(world, entrances, *company)))
            continue;
        const auto size = Footprint(*company);
        const auto radius = company->formation.body_radius_m;
        const auto scale = fort.wall_half_thickness / .8f;
        for (const auto &entrance : entrances) {
            if (!entrance.segment || !HasEntrance(fort, *company, entrance) ||
                EntranceDistance(*company, entrance.approach.position) > (fort.castle_town ? 30.f * scale : 22.f) ||
                (!UsesTacticalBreachLane(world, {.segment = entrance.segment}) && claimed.contains(entrance.segment)))
                continue;
            const auto face = Forward(entrance.approach.yaw);
            if (Dot(company->pose.position - entrance.approach.position, face) > 0.f)
                continue;
            for (float depth : {3.5f, 6.f, 9.5f}) {
                const Pose goal{entrance.approach.position + face * (.5f * size.depth_m + depth * scale),
                                entrance.approach.yaw};
                if ((entrance.outer && !InDaykanOuterCurtain(fort, goal.position)) ||
                    (!entrance.outer && !InFortressCourtyard(fort, goal.position)) ||
                    !SiegePostFree(world, *company, goal))
                    continue;
                const auto *portal = IngressBerthEntrance(fort, *company, goal, authored);
                if (!portal || portal->segment != entrance.segment || portal->approach.position != entrance.approach.position)
                    continue;
                bool blocked = false;
                const auto path = FindTransit(world, *company, goal, entrance.segment, &blocked,
                                              entrance.approach.position);
                if (!path || blocked || (!UsesTacticalBreachLane(world, *path) &&
                    FindFortressPassageFiles(world, *company, *path, nullptr, {}, true).Blocked()))
                    continue;
                const auto speed = company->speed;
                const auto approach = Distance(company->pose.position, path->entry) / speed;
                const auto transit = (Distance(path->entry, path->exit) +
                    PassageExitStep(radius) * float(company->units.size() - 1)) / speed;
                const auto deploy = Distance(path->exit, goal.position) / speed;
                proposals.push_back({{company->id, company->team, *path, radius, size, true},
                                     AssaultPotential(fort, entrance), approach, transit, deploy});
            }
        }
    }

    for (const auto &slot : SelectSiegePassageAssignments(std::move(proposals), passes)) {
        const auto *company = FindRegiment(world, slot.regiment);
        if (SiegePostFree(world, *company, slot.path.destination) &&
            OrderAssaultApproach(world, *company, slot.path.destination)) {
            committed.insert(slot.regiment);
            claimed.insert(slot.path.segment);
        }
    }
    for (const auto &slot : passes)
        claimed.insert(slot.path.segment);
    return committed;
}

bool SiegeBow(const UnitState &unit) {
    return unit.archer && (unit.ranged_weapon == RangedWeapon::Bow || unit.ranged_weapon == RangedWeapon::Crossbow);
}

bool BowCompany(const World &world, const RegimentState &regiment) {
    return FootRegiment(world, regiment) && std::ranges::count_if(regiment.units, [&](UnitId id) {
        return SiegeBow(*FindUnit(world, id));
    }) > std::ssize(regiment.units) / 2;
}

bool BowCompanySpent(const World &world, const RegimentState &regiment) {
    return BowCompany(world, regiment) && std::ranges::none_of(regiment.units, [&](UnitId id) {
        const auto &unit = *FindUnit(world, id);
        return SiegeBow(unit) && HasProjectileAmmunition(world, unit);
    });
}

bool AdvanceDaykanBowReserve(World &world, RegimentState &regiment, const Approach &side,
                             Pose firing_post, bool ward) {
    const auto &fort = *world.scenario.fortress;
    const auto start = regiment.pose.position;
    const auto offset = firing_post.position - start;
    const float forward = Dot(offset, side.inward);
    if (forward < 3.f)
        return false;
    constexpr float LegLength = 22.f;
    const float shoulder = .5f * Footprint(regiment).width_m + .5f;
    const auto lead = side.inward * std::min(forward, LegLength) +
        side.lateral * std::clamp(Dot(offset, side.lateral), -shoulder, shoulder);
    const float remaining = Length(offset);
    std::optional<Pose> best;
    float best_distance = remaining - 1.f;
    const auto march = [&](Pose post) {
        Order order;
        order.recipient = regiment.id;
        order.type = OrderType::MoveTo;
        order.point = post.position;
        order.facing = post.yaw;
        order.priority = SiegeStagePriority;
        order.pace = MovementPace::March;
        order.delivery_tick = order.created_tick = world.tick;
        return SubmitOrder(world, order) == Status::Ok;
    };
    auto from_post = regiment;
    for (const float fraction : {1.f, .67f, .33f, 0.f}) {
        for (const float flank : {0.f, -shoulder, shoulder, -2.f * shoulder, 2.f * shoulder,
                                  -.9f * LegLength, .9f * LegLength}) {
            const auto leg = lead * fraction + side.lateral * flank;
            const float length = Length(leg);
            if (length < 3.f)
                continue;
            const Pose post{start + leg * std::min(1.f, LegLength / length), side.yaw};
            const float distance = Distance(post.position, firing_post.position);
            if (InDaykanOuterCurtain(fort, post.position) != ward ||
                InFortressCourtyard(fort, post.position) || !SiegePostFree(world, regiment, post) ||
                FindFormationRoute(FlatNavigationService{}, world, regiment, post).status != Status::Ok)
                continue;
            // Take a shoulder leg when it opens a clear march around the screen.
            from_post.pose = post;
            if (FindFormationRoute(FlatNavigationService{}, world, from_post, firing_post).status == Status::Ok)
                return march(post);
            if (distance < best_distance) {
                best_distance = distance;
                best = post;
            }
        }
    }
    return best && march(*best);
}

bool StageDaykanBowSupport(World &world, const NavigationService &nav, RegimentState &regiment,
                            const Approach &side, float range) {
    constexpr Tick RetryTicks = 40;
    if (regiment.speed <= 0.f || regiment.melee_engaged || regiment.fire_discipline == FireDiscipline::Cease ||
        IsFireDesignation(regiment.fire_directive.mode) || world.tick % RetryTicks != regiment.id.value % RetryTicks)
        return false;
    if (IsHolding(regiment.ai_action) && std::ranges::any_of(regiment.units, [&](UnitId id) {
            const auto &unit = *FindUnit(world, id);
            const auto ready = unit.ranged_attack ? unit.ranged_ready_tick : unit.ready_tick;
            return unit.alive && SiegeBow(unit) && ready > world.tick && HasProjectileAmmunition(world, unit);
        }))
        return true;

    const auto &fort = *world.scenario.fortress;
    const auto stand = regiment.pose.position;
    const bool ward = InDaykanOuterCurtain(fort, stand);
    const auto clear = [&](Pose post, Vec3 target) {
        const auto displacement = target - post.position;
        const float gap = std::hypot(displacement.x, displacement.y);
        return gap <= range && Dot(Forward(post.yaw), displacement) > .75f * gap &&
            FortressAllowsShot(world, post.position, target) &&
            !EvaluateTerrainShot(post.position, target, world.scenario.obstacles).blocked &&
            (!world.scenario.hill || HillHasLineOfSight(*world.scenario.hill, post.position, target));
    };
    using Target = std::pair<float, Vec3>;
    std::map<std::pair<float, float>, Target> sectors;
    const float sector_width = std::clamp(.5f * Footprint(regiment).width_m, 4.f, 12.f);
    const bool stalled = StalledSiegeStage(regiment, world.tick);
    const bool failed = regiment.order && regiment.order->priority == SiegeStagePriority &&
        regiment.order->status == OrderStatus::Failed;
    for (const auto &unit : world.units) {
        const auto point = unit.pose.position;
        if (!unit.alive || !unit.archer || unit.platform != BattlePlatform::None ||
            point.z < fort.center.z + .5f * fort.walk_height || UnitTeam(world, unit) != fort.defending_team)
            continue;
        if (!failed && !stalled && regiment.siege_firing_post && clear(*regiment.siege_firing_post, point))
            return false;
        const auto local = point - fort.center;
        const std::pair sector{std::floor(local.x / sector_width), std::floor(local.y / sector_width)};
        const Target target{ProjectileDistance(stand, point), point};
        const auto [entry, added] = sectors.try_emplace(sector, target);
        if (!added && target.first < entry->second.first)
            entry->second = target;
    }
    regiment.siege_firing_post.reset();
    if (sectors.empty())
        return false;
    DeploySiegeBowFormation(world, nav, regiment);
    const auto size = Footprint(regiment);
    const float minimum_depth = .5f * size.depth_m + 4.f * (fort.wall_half_thickness / .8f);
    const float shoulder = .5f * size.width_m + .5f;
    std::vector<Target> nearest;
    nearest.reserve(sectors.size());
    for (const auto &sector : sectors)
        nearest.push_back(sector.second);
    std::ranges::stable_sort(nearest, {}, &Target::first);

    std::vector<Pose> detours;
    std::optional<Pose> firing_objective;
    const auto occupy = [&](Pose post) {
        regiment.siege_firing_post = post;
        StageRegiment(world, regiment, post.position, post.yaw);
        return true;
    };
    const auto retry = world.tick / RetryTicks;
    // Sample separate wall sectors, then look behind and beside the preferred
    // position before spending a grid search on a blocked line of march.
    constexpr size_t SectorsPerRetry = 6;
    for (size_t index = 0; index < std::min(nearest.size(), SectorsPerRetry); ++index) {
        const size_t sector = index < 3 || nearest.size() <= SectorsPerRetry ? index :
            3 + (3 * retry + index - 3) % (nearest.size() - 3);
        const auto &[distance, target] = nearest[sector];
        auto wall = target;
        wall.z = fort.center.z;
        const auto post_at = [&](Vec3 point) {
            const auto aim = wall - point;
            return Pose{point, std::atan2(aim.y, aim.x)};
        };
        const auto use_post = [&](Pose post) {
            if (InDaykanOuterCurtain(fort, post.position) != ward || InFortressCourtyard(fort, post.position) ||
                !clear(post, target))
                return false;
            if (!firing_objective && FormationTerrainFits(world, post, size))
                firing_objective = post;
            if (((failed || stalled) && Distance(post.position, regiment.order->point) < .75f) ||
                !SiegePostFree(world, regiment, post))
                return false;
            if (post.position == stand ||
                FindFormationRoute(FlatNavigationService{}, world, regiment, post).status == Status::Ok)
                return occupy(post);
            if (std::ranges::find(detours, post) == detours.end())
                detours.push_back(post);
            return false;
        };
        if (distance <= range && use_post(post_at(stand)))
            return true;
        constexpr std::array offsets{0.f, -1.f, 1.f};
        for (const float fraction : {.58f, .73f, .88f, .95f}) {
            const auto origin = wall - side.inward * std::max(fraction * range, minimum_depth);
            for (size_t offset = 0; offset < offsets.size(); ++offset)
                if (use_post(post_at(origin + side.lateral * (offsets[(retry + offset) % offsets.size()] * shoulder))))
                    return true;
        }
    }
    if (!detours.empty()) {
        const auto post = detours[(retry + regiment.id.value) % detours.size()];
        if (FindFormationRoute(EquipmentApproachNavigation(nav), world, regiment, post).status == Status::Ok)
            return occupy(post);
    }
    if (LiveOrder(regiment, SiegeStagePriority) && regiment.order->type == OrderType::MoveTo &&
        regiment.order->pace == MovementPace::March && !stalled)
        return true;
    if (!firing_objective) {
        auto wall = nearest.front().second;
        wall.z = fort.center.z;
        firing_objective = Pose{wall - side.inward * std::max(.8f * range, minimum_depth), side.yaw};
    }
    return AdvanceDaykanBowReserve(world, regiment, side, *firing_objective, ward);
}

constexpr int SiegeBowWithdrawalPriority = SiegeAssaultPriority;

bool StageBowRotation(World &world, const NavigationService &nav, RegimentState &regiment) {
    if (!BowCompany(world, regiment) || regiment.speed <= 0.f)
        return false;
    if (!BowCompanySpent(world, regiment)) {
        if (!regiment.siege_firing_post)
            return false;
        DeploySiegeBowFormation(world, nav, regiment);
        const auto post = *regiment.siege_firing_post;
        StageRegiment(world, regiment, post.position, post.yaw);
        return true;
    }

    if (regiment.melee_engaged || LiveOrder(regiment, SiegeBowWithdrawalPriority) ||
        (regiment.order && regiment.order->priority == SiegeBowWithdrawalPriority &&
         regiment.order->type == OrderType::MoveTo && regiment.order->status == OrderStatus::Completed))
        return true;
    if (regiment.order && regiment.order->priority == SiegeBowWithdrawalPriority && world.tick % 20 != 0)
        return true;

    const auto &fort = *world.scenario.fortress;
    auto side = ForSide(fort, regiment.pose.position);
    if (fort.castle_town && !InDaykanOuterCurtain(fort, regiment.pose.position)) {
        const auto gate = FortressOuterGateSegment(world);
        if (gate)
            side = ForOuterGate(fort, world.scenario.siege_segments[gate - 1].bounds, SiegeSegmentAimPoint(world, gate));
    }
    if (!regiment.siege_firing_post && (!regiment.order || regiment.order->priority != SiegeBowWithdrawalPriority))
        regiment.siege_firing_post = Pose{regiment.pose.position, side.yaw};
    const auto size = Footprint(regiment);
    const float shoulder = size.width_m + 2.f;
    for (const float retreat : {size.depth_m + 12.f, size.depth_m + 6.f}) {
        for (const float flank : {shoulder, -shoulder, 0.f}) {
            const auto back = side.inward * (InFortressCourtyard(fort, regiment.pose.position) ? retreat : -retreat);
            const Pose post{regiment.pose.position + back + side.lateral * flank, side.yaw};
            if (!SiegePostFree(world, regiment, post) ||
                FindFormationRoute(nav, world, regiment, post).status != Status::Ok)
                continue;
            Order order;
            order.recipient = regiment.id;
            order.type = OrderType::MoveTo;
            order.point = post.position;
            order.facing = post.yaw;
            order.priority = SiegeBowWithdrawalPriority;
            order.created_tick = order.delivery_tick = world.tick;
            SubmitOrder(world, order);
            return true;
        }
    }
    return true;
}

void ReplaceSpentBows(World &world, const NavigationService &nav, std::span<RegimentState *> attackers) {
    if (world.tick % 20 != 0)
        return;
    for (auto *spent : attackers) {
        if (!spent->siege_firing_post || !BowCompanySpent(world, *spent))
            continue;
        const auto post = *spent->siege_firing_post;
        if (RectanglesOverlap(post, Footprint(*spent), spent->pose, Footprint(*spent)))
            continue;
        std::vector<std::pair<float, RegimentState *>> reserve;
        for (auto *candidate : attackers) {
            if (candidate == spent || candidate->siege_firing_post || candidate->melee_engaged ||
                candidate->speed <= 0.f || SiegeBowRange(world, *candidate) <= 0.f)
                continue;
            const auto displacement = post.position - candidate->pose.position;
            if (Dot(displacement, Forward(post.yaw)) < 2.f)
                continue;
            reserve.emplace_back(Length(displacement), candidate);
        }
        std::ranges::sort(reserve, {}, [](const auto &next) { return std::pair{next.first, next.second->id}; });
        for (const auto &entry : reserve) {
            auto &candidate = *entry.second;
            if (!SiegePostFree(world, candidate, post) ||
                FindFormationRoute(nav, world, candidate, post).status != Status::Ok)
                continue;
            candidate.siege_firing_post = post;
            spent->siege_firing_post.reset();
            break;
        }
    }
}
} // namespace

std::vector<SiegePassageAssignment> SiegePassageAssignmentsDebug(const World &world) {
    std::vector<SiegePassageAssignment> assignments;
    if (world.scenario.rules.tactical_command && world.scenario.fortress)
        for (const auto &reservation : CollectSiegePassages(world))
            assignments.push_back({reservation.regiment, reservation.path.segment, reservation.path.entry,
                                   reservation.path.exit, reservation.path.destination, reservation.pending});
    return assignments;
}

std::vector<SiegePotentialPoint> SiegeDefenseObjectives(const World &world) {
    return world.scenario.fortress ? DefensePosts(world) : std::vector<SiegePotentialPoint>{};
}

std::vector<SiegePotentialPoint> SiegePotentialDebug(const World &world, bool ramparts) {
    std::vector<SiegePotentialPoint> points;
    if (!world.scenario.fortress || world.siege_segments.empty())
        return points;
    const auto &fort = *world.scenario.fortress;
    if (!ramparts) {
        for (const auto &entrance : AssaultEntrances(world)) {
            points.push_back({entrance.approach.position, entrance.segment ? SiegePotentialKind::Breach :
                SiegePotentialKind::Entrance, AssaultPotential(fort, entrance)});
        }
        const auto players = PlayerSiegeRegiments(world);
        for (const auto &relief : EquipmentReliefs(world))
            if (relief.owner || std::ranges::any_of(world.regiments, [&](const RegimentState &regiment) {
                    return IsSiegeAttacker(world, regiment.team) && AssaultInfantry(world, regiment) &&
                        CanFollowEquipment(world, regiment, relief, players, true);
                }))
                points.push_back({relief.peak.position, SiegePotentialKind::Equipment,
                                  AssaultDistanceCredit(fort, relief.strength)});
    }
    AppendDeckPotentialDebug(world, ramparts, points);
    return points;
}

std::vector<SiegePotentialPoint> AssaultCourts(const MarchFortress &fort) {
    const auto flags = MarchFortressRallyFlags(fort);
    const auto scale = fort.wall_half_thickness / .8f;
    if (fort.castle_town) {
        const auto inner = fort.center + Vec3{-fort.half_width + 7.f * scale, fort.gate_y_offset};
        return {{flags.back(), SiegePotentialKind::OuterCourt, 55.f},
                {inner, SiegePotentialKind::InnerCourt, 76.f},
                {flags.front(), SiegePotentialKind::CitadelCourt, 100.f}};
    }
    std::vector<SiegePotentialPoint> courts;
    if (const auto court = MarchPalaepaphosCourt(fort))
        courts.push_back({court->center, SiegePotentialKind::OuterCourt, 55.f});
    courts.push_back({flags.front(), SiegePotentialKind::InnerCourt, 76.f});
    return courts;
}

// Max rather than sum keeps the saddle between two lanes in a broad breach.
// A slow decay across open yards gives direction even in an empty fortress.
float SiegeGroundScore(const MarchFortress &fort, std::span<const SiegePotentialPoint> sources, Vec3 point,
                       SiegePotentialLayer layer) {
    const auto enclosure = GroundDefenseCourt(fort, point);
    float score = 0.f;
    for (const auto &source : sources) {
        const bool court = source.kind == SiegePotentialKind::OuterCourt ||
            source.kind == SiegePotentialKind::InnerCourt || source.kind == SiegePotentialKind::CitadelCourt;
        const bool equipment = source.kind == SiegePotentialKind::Equipment || source.kind == SiegePotentialKind::Entrance;
        if ((court || equipment || layer == SiegePotentialLayer::Defense) &&
            GroundDefenseCourt(fort, source.position) != enclosure)
            continue;
        const auto distance = Distance(point, source.position);
        if (equipment && fort.castle_town && !enclosure && layer == SiegePotentialLayer::Attack) {
            constexpr float core = 24.f;
            const auto reach = EquipmentQueueRange(fort, source.position);
            const auto tail = 1.f - std::clamp((distance - core) / (reach - core), 0.f, 1.f);
            score = std::max(score, (source.value - 2.f * std::min(distance, core)) * tail);
            continue;
        }
        const bool assault_route = layer == SiegePotentialLayer::Attack &&
            (equipment || source.kind == SiegePotentialKind::Breach);
        const float decay = court ? (source.kind == SiegePotentialKind::CitadelCourt ? 1.7f : .65f) :
            assault_route ? 2.f : 4.f;
        score = std::max(score, source.value - decay * distance);
    }
    return score;
}

std::vector<SiegePotentialPoint> SiegePotentialDebug(const World &world, SiegePotentialLayer layer) {
    if (layer == SiegePotentialLayer::Ramparts)
        return SiegePotentialDebug(world, true);
    if (!world.scenario.fortress || world.siege_segments.empty())
        return {};
    const auto &fort = *world.scenario.fortress;
    std::vector<SiegePotentialPoint> points;
    if (layer == SiegePotentialLayer::Defense) {
        points = SiegeDefenseObjectives(world);
        for (const auto &court : CourtIntruders(world))
            for (const auto &[cell, target] : court)
                points.push_back({target->pose.position, SiegePotentialKind::Intruder, 90.f});
    } else {
        points = SiegePotentialDebug(world, false);
        const auto courts = AssaultCourts(fort);
        for (auto &point : points)
            point.value = point.kind == SiegePotentialKind::Courtyard ? SiegeGroundScore(fort, courts, point.position) :
                AssaultStrength(fort, point.value);
        points.insert(points.end(), courts.begin(), courts.end());
    }

    // Bound the overlay independently of scenario size and army headcount.
    constexpr float pitch = 4.f;
    const auto bounds = world.scenario.field_bounds.value_or(TerrainFieldBounds{180.f, 132.f});
    const int nx = int(std::min(48.f, bounds.half_width_m / pitch));
    const int ny = int(std::min(36.f, bounds.half_height_m / pitch));
    std::vector<SiegePotentialPoint> sources;
    std::ranges::copy_if(points, std::back_inserter(sources), [](const auto &p) {
        return p.kind != SiegePotentialKind::Courtyard;
    });
    points.reserve(points.size() + size_t(2 * nx + 1) * size_t(2 * ny + 1));
    for (int y = -ny; y <= ny; ++y) {
        for (int x = -nx; x <= nx; ++x) {
            const Vec3 point{float(x) * pitch, float(y) * pitch, fort.center.z};
            if (UnitTerrainLimit(world, point, point, .2f) < 1.f)
                continue;
            const auto value = SiegeGroundScore(fort, sources, point, layer);
            const auto court = GroundDefenseCourt(fort, point);
            const uint8_t enclosure = !court ? 0 : *court == DefenseCourt::Outer ? 1 : 2;
            points.push_back({point, SiegePotentialKind::Terrain, value, pitch, enclosure});
        }
    }
    return points;
}

std::optional<Pose> FortressGateDefensePost(const World &world) {
    const auto gate = FortressGateSegment(world);
    if (!world.scenario.fortress || !gate || SiegeSegmentIntact(world, gate))
        return {};
    const auto &fort = *world.scenario.fortress;
    if (const auto court = ActivePalaepaphosCourt(fort, world.scenario.obstacles))
        return Pose{court->Point(2.5f, FortressOuterGateSegment(world) ? 11.5f : 9.5f), Pi};
    auto point = SiegeSegmentAimPoint(world, gate);
    point.z = fort.center.z;
    const auto side = ForSide(fort, point);
    return Pose{point - side.inward * (.5f * fort.wall_half_thickness), side.yaw + Pi};
}

bool CanGuardFortressGate(const UnitState &unit) {
    return unit.alive && !unit.archer && unit.speed > 0.f &&
        unit.control == ControlMode::FormationControlled;
}

bool UsesFortressGateDefense(const World &world, const RegimentState &regiment) {
    if (!world.scenario.fortress || regiment.team != world.scenario.fortress->defending_team ||
        regiment.wall_detachment || regiment.units.empty() || !LiveOrder(regiment, SiegeAssaultPriority) ||
        regiment.order->type != OrderType::HoldLine || regiment.order->player_direct ||
        FortressAssaultOrdersOverride(world, regiment))
        return false;
    const auto post = FortressGateDefensePost(world);
    return post && regiment.order->point == post->position && regiment.order->facing == post->yaw &&
        std::ranges::any_of(regiment.units, [&](UnitId id) { return CanGuardFortressGate(*FindUnit(world, id)); });
}

PathResult FindFortressTransitRoute(const World &world, const RegimentState &regiment, Pose goal) {
    if (regiment.panic || IsDeploying(world, regiment) || EquipmentReserved(world, regiment))
        return {Status::NoPath, {}};
    const auto transit = FindTransit(world, regiment, goal);
    if (!transit)
        return {Status::NoPath, {}};
    const auto heading = transit->exit - transit->entry;
    const float yaw = std::atan2(heading.y, heading.x);
    PathResult path{Status::Ok, {{transit->entry, yaw}, {transit->exit, yaw}}};
    if (transit->segment == FortressGateSegment(world)) {
        const auto court = ActivePalaepaphosCourt(*world.scenario.fortress, world.scenario.obstacles);
        if (court && (heading.x > 0.f || FortressOuterGateSegment(world))) {
            for (const Vec3 turn : heading.x > 0.f ? court->Passage() : court->ExitPassage()) {
                const auto leg = turn - path.waypoints.back().position;
                path.waypoints.push_back({turn, std::atan2(leg.y, leg.x)});
            }
        }
    }
    path.waypoints.push_back(goal);
    return path;
}

namespace {
class NavigationAroundPortals : public NavigationService {
public:
    NavigationAroundPortals(const NavigationService &navigation, std::span<const FormationBlock> portals)
        : navigation_(navigation), portals_(portals) {}
    PathResult FindPath(const PathRequest &request) const override {
        std::vector<FormationBlock> occupied(request.occupied.begin(), request.occupied.end());
        occupied.insert(occupied.end(), portals_.begin(), portals_.end());
        auto detour = request;
        detour.occupied = occupied;
        auto route = navigation_.FindPath(detour);
        auto from = request.start;
        for (const auto waypoint : route.waypoints) {
            if (std::ranges::any_of(portals_, [&](const auto &portal) {
                    return SweepLimit(from, waypoint, request.footprint, portal.pose, portal.footprint) < 1.f;
                }))
                return {Status::NoPath, {}};
            from = waypoint;
        }
        return route;
    }

private:
    const NavigationService &navigation_;
    std::span<const FormationBlock> portals_;
};

bool InspectAlternateOpenings(const World &world, const RegimentState &regiment, uint32_t blocked_portal,
                              std::vector<FormationBlock> &occupied) {
    const auto &fort = *world.scenario.fortress;
    const auto &sections = world.scenario.siege_segments;
    const bool outer = sections[blocked_portal - 1].kind == SiegeSegmentKind::OuterGate;
    bool clear = false;
    for (uint32_t id = 1; id <= world.siege_segments.size(); ++id) {
        const auto &section = sections[id - 1];
        if (SiegeSegmentIntact(world, id) || (section.kind == SiegeSegmentKind::OuterGate) != outer)
            continue;
        const auto &box = section.bounds;
        const Vec3 center{std::midpoint(box.min_x, box.max_x), std::midpoint(box.min_y, box.max_y), fort.center.z};
        const Vec3 extents{center.x - box.min_x, center.y - box.min_y};
        const auto side = outer ? ForOuterGate(fort, box, center) : ForSide(fort, center);
        const auto offset = side.inward * TransitMouth(fort, outer, extents, side.inward,
                                                     regiment.formation.body_radius_m);
        const FortressTransit transit{.segment = id, .entry = center - offset, .exit = center + offset};
        if (id == blocked_portal || FindFortressPassageFiles(world, regiment, transit).Blocked())
            occupied.push_back({{center, 0.f}, {box.max_y - box.min_y, box.max_x - box.min_x}});
        else
            clear = true;
    }
    return clear;
}
} // namespace

void ReplanStalledBreach(World &world, RegimentState &regiment) {
    const auto &stalled = *regiment.fortress_transit;
    bool blocked = false;
    auto alternate = FindTransit(world, regiment, stalled.destination, 0, &blocked);
    if (alternate && !blocked &&
        !BreachLaneReserved(world, regiment, *alternate) &&
        !FindFortressPassageFiles(world, regiment, *alternate, nullptr, {}, true).Blocked()) {
        alternate->order = stalled.order;
        alternate->progress_tick = world.tick;
        alternate->best_remaining_m = std::numeric_limits<float>::max();
        regiment.fortress_transit = alternate;
        return;
    }
    regiment.order->status = OrderStatus::Failed;
    regiment.fortress_transit.reset();
    regiment.decision_tick = 0;
}

bool UpdateFortressTransit(World &world, RegimentState &regiment, const NavigationService *new_order_navigation) {
    const auto &order = regiment.order;
    if (!order || order->status != OrderStatus::Active || order->type != OrderType::MoveTo ||
        regiment.panic || regiment.following_officer || IsDeploying(world, regiment) ||
        EquipmentReserved(world, regiment) || regiment.units.empty()) {
        regiment.fortress_transit.reset();
        return false;
    }
    if (regiment.fortress_transit && regiment.fortress_transit->order == order->id)
        return true;
    regiment.fortress_transit.reset();
    if (!new_order_navigation || !world.scenario.fortress || world.siege_segments.empty())
        return false;
    const auto heading = order->point - regiment.pose.position;
    const Pose goal{order->point, order->facing.value_or(std::atan2(heading.y, heading.x))};
    bool wait_for_passage = false;
    const auto transit_order = world.scenario.rules.tactical_command && order->priority == SiegeAssaultPriority &&
        !order->player_direct;
    auto transit = transit_order
        ? FindSiegeOrderTransit(world, regiment, goal, AssaultEntrances(world, true), &wait_for_passage)
        : FindTransit(world, regiment, goal, 0, &wait_for_passage);
    if (!transit)
        return false;
    if (order->priority != SiegeAssaultPriority) {
        if (!UsesDaykanPassageFiles(world, *transit)) {
            if (FindFormationRoute(*new_order_navigation, world, regiment, goal).status == Status::Ok)
                return false;
        } else if (wait_for_passage) {
            std::vector<FormationBlock> occupied;
            if (InspectAlternateOpenings(world, regiment, transit->segment, occupied)) {
                const NavigationAroundPortals detour(*new_order_navigation, occupied);
                auto route = FindFormationRoute(detour, world, regiment, goal);
                if (route.status == Status::Ok && !route.waypoints.empty()) {
                    regiment.route = std::move(route.waypoints);
                    regiment.waypoint = 0;
                    regiment.ai_action = OrderType::MoveTo;
                    regiment.ai_target = {};
                    regiment.march_lane.reset();
                    regiment.order->maneuver_group = 0;
                    return false;
                }
            }
        }
    }
    transit->order = order->id;
    transit->progress_tick = world.tick;
    transit->best_remaining_m = std::numeric_limits<float>::max();
    regiment.fortress_transit = transit;
    regiment.ai_action = OrderType::MoveTo;
    regiment.ai_target = {};
    regiment.route.clear();
    regiment.waypoint = 0;
    regiment.march_lane.reset();
    return true;
}

void PlanFortressAssault(World &world, const NavigationService &nav) {
    if (!world.scenario.fortress || world.siege_segments.empty())
        return;

    const auto &fort = *world.scenario.fortress;
    const auto player_regiments = PlayerSiegeRegiments(world);
    PlanFortressRam(world, nav, player_regiments);
    PlanFortressTowerSupport(world, nav, player_regiments);
    PlanFortressLadder(world, nav, player_regiments);
    std::set<RegimentId> protected_regiments = player_regiments;
    if (world.tick % 10 == 0)
        PlanCourtyardDefense(world, player_regiments, protected_regiments);
    for (const auto &regiment : world.regiments)
        if (regiment.team == fort.defending_team && InterceptingCourtyard(regiment))
            protected_regiments.insert(regiment.id);
    if (world.tick % 20 == 0)
        ReinforceSector(world, nav, protected_regiments);
    for (const auto &regiment : world.regiments)
        if (regiment.team == fort.defending_team && SectorOrder(regiment))
            protected_regiments.insert(regiment.id);
    ReplenishFortressDefenders(world, protected_regiments);
    const auto breaches = std::ranges::count_if(world.siege_segments, [](const auto &part) {
        return part.remaining_hits == 0;
    });
    const auto gate = FortressGateSegment(world);
    const auto first_outer_gate = fort.castle_town ? FortressOuterGateSegment(world) : 0;
    const auto breached_outer_gate = fort.castle_town ? BreachedOuterGate(world) : 0;
    const auto outer_gate = breached_outer_gate ? breached_outer_gate : first_outer_gate;
    const auto outer = outer_gate ? SiegeSegmentAimPoint(world, outer_gate) : Vec3{};
    const auto outer_side = outer_gate
        ? ForOuterGate(fort, world.scenario.siege_segments[outer_gate - 1].bounds, outer) : Approach{};
    const auto west = first_outer_gate ? SiegeSegmentAimPoint(world, first_outer_gate) : Vec3{};
    const bool gate_open = gate && !SiegeSegmentIntact(world, gate);
    const bool select_gate_assault = gate_open && world.tick % 10 == 0;
    bool wall_breached = false;
    for (uint32_t id = 1; id <= world.siege_segments.size() && !wall_breached; ++id)
        wall_breached = SiegeWallSectionCollapsed(world, id);
    const auto court_gate = !fort.castle_town ? FortressOuterGateSegment(world) : 0;
    const auto gate_point = gate_open ? std::optional{SiegeSegmentAimPoint(world, court_gate ? court_gate : gate)} : std::nullopt;
    // On a small assault the devices can commit every company. Keep the
    // gate escort in reserve from the outset so it reaches the second door intact.
    const bool reserve_gate_company = court_gate &&
        std::ranges::count_if(world.scenario.regiments, [&](const RegimentSpec &company) {
            return IsSiegeAttacker(world, company.team);
        }) <= std::ssize(world.siege_equipment);
    const auto gate_approach = reserve_gate_company
        ? std::optional{SiegeSegmentAimPoint(world, court_gate)} : gate_point;
    std::set<uint32_t> occupied_breaches;
    for (const auto &equipment : world.siege_equipment)
        if (equipment.kind == SiegeEquipmentKind::Ram && equipment.phase == SiegeEquipmentPhase::Withdrawing)
            occupied_breaches.insert(equipment.siege_segment);
    for (const auto &regiment : world.regiments)
        if (regiment.fortress_transit && !regiment.units.empty() && IsSiegeAttacker(world, regiment.team))
            occupied_breaches.insert(regiment.fortress_transit->segment);
    auto outer_ground = outer;
    outer_ground.z = fort.center.z;
    const AssaultEntrance outer_entrance{{outer_ground, outer_side.yaw}, breached_outer_gate, true};
    const bool consider_tower_feeders = fort.castle_town && breached_outer_gate && world.tick % 10 == 0 &&
        !occupied_breaches.contains(breached_outer_gate);
    std::set<RegimentId> tower_feeders;
    std::vector<RegimentState *> candidates;
    for (auto &regiment : world.regiments) {
        if (player_regiments.contains(regiment.id) || ImmuneToSiegeAI(world, regiment) ||
            FortressAssaultOrdersOverride(world, regiment))
            continue;
        if (AssignedToSiegeTower(world, regiment)) {
            const auto &order = regiment.order;
            if (!consider_tower_feeders || regiment.melee_engaged || !order || order->status != OrderStatus::Completed ||
                !order->target_regiment || !AssaultInfantry(world, regiment) || !HasEntrance(fort, regiment, outer_entrance) ||
                !NearDaykanEntrance(fort, regiment, outer_entrance) ||
                std::ranges::none_of(world.siege_towers, [&](const SiegeTowerState &tower) {
                    return tower.phase == SiegeTowerPhase::Deployed && tower.regiment == order->target_regiment;
                }))
                continue;
            tower_feeders.insert(regiment.id);
        }
        if (IsSiegeAttacker(world, regiment.team)) {
            candidates.push_back(&regiment);
        } else if (regiment.team == fort.defending_team &&
                   std::abs(regiment.pose.position.z - fort.center.z) < .25f &&
                   !UsesFortressGateDefense(world, regiment) && !protected_regiments.contains(regiment.id)) {
            if (InFortressCourtyard(fort, regiment.pose.position) && FootRegiment(world, regiment)) {
                if (const auto range = SiegeBowRange(world, regiment); range > 0.f) {
                    StageDefendingBows(world, nav, regiment, range);
                    continue;
                }
            }
            if (outer_gate && !gate_open && !regiment.melee_engaged && !FortressAssaultOrdersOverride(world, regiment)) {
                const auto station = std::ranges::lower_bound(world.scenario.regiments, regiment.id, {}, &RegimentSpec::id);
                const float scale = fort.wall_half_thickness / .8f;
                if (station != world.scenario.regiments.end() && station->id == regiment.id &&
                    station->pose.position.x >= west.x && station->pose.position.x < 55.f * scale &&
                    std::abs(station->pose.position.y) < 65.f * scale)
                    StageRegiment(world, regiment, station->pose.position, station->pose.yaw);
            }
        }
    }
    const auto entrances = AssaultEntrances(world);
    const auto reliefs = EquipmentReliefs(world);
    unsigned equipment_route_probes = 4;
    auto equipment_queues = fort.castle_town || world.tick % 10 == 0
        ? EquipmentApproachQueues(world, entrances) : std::vector<unsigned>{};
    CommitAssaultWaves(world, candidates, entrances);
    const bool tactical = world.scenario.rules.tactical_command;
    const auto allocated = tactical ? PlanTacticalPassages(world, candidates, entrances, occupied_breaches) :
        std::set<RegimentId>{};
    if (tactical)
        for (const auto &entrance : entrances)
            if (UsesTacticalBreachLane(world, {.segment = entrance.segment}))
                occupied_breaches.insert(entrance.segment);
    ReplaceSpentBows(world, nav, candidates);
    const auto lining_up = [&](const RegimentState &regiment) {
        return gate_open && LiveOrder(regiment, SiegeStagePriority) &&
            std::ranges::any_of(GateApproachPosts(fort, *gate_point, regiment), [&](Pose post) {
                return regiment.order->point == post.position;
            });
    };
    bool approach_reserved = std::ranges::any_of(candidates, [&](const RegimentState *regiment) {
        return lining_up(*regiment);
    });
    const bool outer_open = breached_outer_gate != 0;
    const bool alternate_outer = outer_open && outer_gate != first_outer_gate;
    bool outer_busy = occupied_breaches.contains(outer_gate) || (outer_open &&
        std::ranges::any_of(world.siege_equipment, [outer_gate](const auto &equipment) {
            return equipment.kind == SiegeEquipmentKind::Ram && equipment.phase == SiegeEquipmentPhase::Withdrawing &&
                equipment.siege_segment == outer_gate;
        }));
    if (outer_open && !outer_busy) {
        std::ranges::sort(candidates, {}, [&](const RegimentState *regiment) {
            return std::pair{Distance(regiment->pose.position, outer), regiment->id};
        });
    }
    if (select_gate_assault && !occupied_breaches.contains(gate)) {
        std::ranges::sort(candidates, {}, [&](const RegimentState *regiment) {
            return std::pair{Distance(regiment->pose.position, *gate_point), regiment->id};
        });
    }
    AssaultProbes daykan_probes;
    if (fort.castle_town && world.tick % 10 == 0) {
        std::vector<std::pair<float, RegimentState *>> approach_order;
        approach_order.reserve(candidates.size());
        for (auto *regiment : candidates) {
            float distance = std::numeric_limits<float>::max();
            if ((!LiveOrder(*regiment, SiegeAssaultPriority) ||
                 CanRedirectEquipmentApproach(world, entrances, *regiment)) && !regiment->melee_engaged &&
                (!regiment->siege_assault_release || world.tick >= *regiment->siege_assault_release)) {
                for (const auto &entrance : entrances)
                    if (entrance.segment && !occupied_breaches.contains(entrance.segment) &&
                        HasEntrance(fort, *regiment, entrance) && NearDaykanEntrance(fort, *regiment, entrance))
                        distance = std::min(distance, EntranceDistance(*regiment, entrance.approach.position));
            }
            approach_order.emplace_back(distance, regiment);
        }
        std::ranges::stable_sort(approach_order, {}, [](const auto &entry) {
            return std::pair{entry.first, entry.second->id};
        });
        const auto eligible_end = std::ranges::find(approach_order, std::numeric_limits<float>::max(),
                                                    &std::pair<float, RegimentState *>::first);
        const auto eligible = eligible_end - approach_order.begin();
        const auto cycle = world.tick / 10;
        // Give the closest formations first use of newly available entrances.
        // Periodic rotation also gives screened companies a turn at the probe budget.
        if (eligible > 1 && cycle % 4 == 3)
            std::rotate(approach_order.begin(), approach_order.begin() + (cycle / 4) % eligible, eligible_end);
        std::ranges::transform(approach_order, candidates.begin(), &std::pair<float, RegimentState *>::second);
    }
    const auto at_alternate_approach = [&](const RegimentState &regiment) {
        return alternate_outer && LiveOrder(regiment, SiegeStagePriority) &&
            Dot(regiment.order->point - outer, outer_side.inward) < 0.f &&
            std::abs(Dot(regiment.order->point - outer, outer_side.lateral)) < .1f;
    };
    bool alternate_approach_reserved = std::ranges::any_of(candidates, [&](const RegimentState *regiment) {
        return at_alternate_approach(*regiment);
    });
    for (auto *candidate : candidates) {
        auto &regiment = *candidate;
        if (allocated.contains(regiment.id))
            continue;
        if (tower_feeders.contains(regiment.id)) {
            // A company waiting behind a deployed tower can use a clear gate.
            // The passage controller skips figures already using the tower.
            if (!occupied_breaches.contains(breached_outer_gate) &&
                (!regiment.siege_assault_release || world.tick >= *regiment.siege_assault_release) &&
                BeginOuterIngress(world, regiment, breached_outer_gate, outer_side, &daykan_probes))
                occupied_breaches.insert(breached_outer_gate);
            continue;
        }
        const auto authored = std::ranges::lower_bound(world.scenario.regiments, regiment.id, {}, &RegimentSpec::id);
        if (authored == world.scenario.regiments.end() || authored->id != regiment.id)
            continue;
        const auto side = ForSide(fort, authored->pose.position);
        const float lane = Dot(authored->pose.position - fort.center, side.lateral);
        const auto battery = std::ranges::find_if(regiment.units, [&](UnitId id) {
            return FindUnit(world, id)->platform == BattlePlatform::Catapult;
        });
        if (battery != regiment.units.end()) {
            if (SiegeSegmentIntact(world, regiment.siege_target))
                continue;
            const auto &gun = *FindUnit(world, *battery);
            if (InBatteryRange(world, gun) && !InFortressCourtyard(fort, regiment.pose.position)) {
                StageRegiment(world, regiment, regiment.pose.position, side.yaw);
            } else if (gun.ammunition_remaining &&
                       std::ranges::any_of(world.siege_segments, [](const auto &part) { return part.remaining_hits; })) {
                const auto depth = std::clamp(.65f * BaseProjectileRange(gun), 12.f, 28.f);
                StageRegiment(world, regiment, side.Position(fort, -depth, lane), side.yaw);
            }
            continue;
        }
        if (!FootRegiment(world, regiment) || regiment.flight_altitude != FlightAltitude::Ground)
            continue;
        const bool inside = InFortressCourtyard(fort, regiment.pose.position);
        const bool gate_company = gate_approach && !fort.castle_town &&
            side.inward == ForSide(fort, *gate_approach).inward &&
            std::abs(Dot(authored->pose.position - *gate_approach, side.lateral)) <= Footprint(regiment).width_m;
        bool entering = LiveOrder(regiment, SiegeAssaultPriority) && regiment.order->type == OrderType::MoveTo;
        if (reserve_gate_company && gate_company && !inside && entering && !regiment.fortress_transit &&
            !InFortressCourtyard(fort, regiment.order->point)) {
            // Once the first door falls, the gate company must not march away
            // to a ladder merely because its previous assault approach is still active.
            regiment.order->status = OrderStatus::Cancelled;
            regiment.route.clear();
            regiment.waypoint = 0;
            regiment.decision_tick = 0;
            entering = false;
        }
        const float bow_range = SiegeBowRange(world, regiment);
        if (fort.castle_town && bow_range > 0.f && !inside && !entering &&
            StageDaykanBowSupport(world, nav, regiment,
                InDaykanOuterCurtain(fort, regiment.pose.position) || !first_outer_gate
                    ? side : ForOuterGate(fort, world.scenario.siege_segments[first_outer_gate - 1].bounds, west),
                bow_range))
            continue;
        if (StageBowRotation(world, nav, regiment))
            continue;
        const bool siege_testudo = authored->siege_testudo && authored->formation.shape == FormationShape::Rectangle;
        if (siege_testudo && !entering)
            SetSiegeTestudo(world, regiment, !inside && FacesDefendedWall(world, regiment));
        // Companies on the main gate road keep their place while the leading files clear it.
        // The wave release still controls when those companies can enter.
        auto *probes = fort.castle_town ? &daykan_probes : nullptr;
        const bool at_entrance = !inside && !gate_company && regiment.siege_assault_release &&
            world.tick >= *regiment.siege_assault_release &&
            std::ranges::any_of(entrances, [&](const AssaultEntrance &entrance) {
                if (!HasEntrance(fort, regiment, entrance) ||
                    (entrance.segment && occupied_breaches.contains(entrance.segment)))
                    return false;
                if (probes && entrance.segment)
                    return NearDaykanEntrance(fort, regiment, entrance);
                if (EntranceDistance(regiment, entrance.approach.position) <= 22.f)
                    return true;
                // Daykan's ladders can take over at feeder depth while they
                // still have space for another company.
                return probes && equipment_queues[&entrance - entrances.data()] < LadderQueueCapacity &&
                    NearDaykanEntrance(fort, regiment, entrance);
            });
        if (at_entrance &&
            AdvanceAssaultWave(world, nav, regiment, entrances, occupied_breaches, equipment_queues, probes))
            continue;
        // A large two-door assault has its own ram relief queue. Keep spare
        // companies available for the light ram if its crew falls at the bend.
        if (!inside && !gate_company && bow_range == 0.f &&
            StageForSiegeEquipment(world, nav, regiment, entrances, reliefs, player_regiments,
                                   !court_gate || reserve_gate_company, equipment_route_probes))
            continue;
        if (!at_entrance && !inside && !gate_company && bow_range == 0.f &&
            StageRearDaykanCompany(world, nav, regiment, entrances, reliefs, equipment_queues, player_regiments,
                                   equipment_route_probes))
            continue;
        if (!at_entrance && !inside && !gate_company &&
            AdvanceAssaultWave(world, nav, regiment, entrances, occupied_breaches, equipment_queues, probes))
            continue;
        const auto near_segment = [&](uint32_t segment) {
            return !probes || std::ranges::any_of(entrances, [&](const AssaultEntrance &entrance) {
                return entrance.segment == segment && HasEntrance(fort, regiment, entrance) &&
                    !probes->Blocked(segment, regiment) && NearDaykanEntrance(fort, regiment, entrance);
            });
        };
        const bool released = !regiment.siege_assault_release || world.tick >= *regiment.siege_assault_release;
        const float outer_depth = Dot(regiment.pose.position - outer, outer_side.inward);
        if (outer_gate && (outer_depth < 0.f || regiment.pose.position.x < west.x)) {
            if (entering)
                continue;
            if (bow_range > 0.f)
                DeploySiegeBowFormation(world, nav, regiment);
            const auto size = Footprint(regiment);
            const float scale = fort.wall_half_thickness / .8f;
            const float outer_lane = Dot(authored->pose.position - outer, outer_side.lateral);
            const float lane_gap = alternate_outer
                ? std::abs(Dot(regiment.pose.position - outer, outer_side.lateral)) : std::abs(outer_lane);
            const bool near_gate = lane_gap < 32.f * scale && bow_range == 0.f;
            if (released && outer_open && !outer_busy && !occupied_breaches.contains(outer_gate) && near_gate &&
                near_segment(outer_gate) && !regiment.melee_engaged && world.tick % 10 == 0 &&
                BeginOuterIngress(world, regiment, outer_gate, outer_side, probes)) {
                outer_busy = true;
                occupied_breaches.insert(outer_gate);
                continue;
            }
            if (alternate_outer) {
                if (released && !outer_busy && !alternate_approach_reserved && bow_range == 0.f &&
                    !regiment.melee_engaged && world.tick % 20 == regiment.id.value % 20) {
                    const auto post = Vec3{outer.x, outer.y, fort.center.z} -
                        outer_side.inward * (.5f * size.depth_m + 7.f * scale);
                    if (FormationTerrainFits(world, {post, outer_side.yaw}, size) &&
                        FindFormationRoute(nav, world, regiment, {post, outer_side.yaw}).status == Status::Ok) {
                        StageRegiment(world, regiment, post, outer_side.yaw);
                        alternate_approach_reserved = true;
                    }
                }
                continue;
            }
            const bool ready = released && outer_open && near_gate && !outer_busy && outer_depth >= -26.f * scale;
            // Retain the depth of the reserve echelons and leave a lane for the ram.
            const float gap = bow_range > 0.f ? std::max(7.f * scale, .53f * bow_range) : (ready ? 2.5f : 7.f) * scale;
            const float authored_depth = Dot(authored->pose.position - outer, outer_side.inward);
            const float depth = std::min(authored_depth + (outer_open ? 18.f : 5.f) * scale,
                                         -.5f * size.depth_m - gap);
            const auto post = Vec3{outer.x, outer.y, fort.center.z} + outer_side.inward * depth +
                outer_side.lateral * (ready ? 0.f : outer_lane);
            StageFootRegiment(world, nav, regiment, outer_side, {post, outer_side.yaw}, bow_range > 0.f,
                              fort.castle_town && bow_range > 0.f);
            continue;
        }
        if (bow_range > 0.f && !entering)
            DeploySiegeBowFormation(world, nav, regiment);
        if (entering && regiment.fortress_transit)
            continue;
        if (inside) {
            EngageCourtyard(world, regiment);
            continue;
        }
        if (entering)
            continue;
        const auto melee_count = std::ranges::count_if(regiment.units, [&](UnitId id) {
            return !FindUnit(world, id)->archer;
        });
        if (released && breaches && melee_count >= std::ssize(regiment.units) - melee_count && !regiment.melee_engaged) {
            const bool gate_available = select_gate_assault && !occupied_breaches.contains(gate);
            if (gate_available && near_segment(gate) && BeginIngress(world, regiment, occupied_breaches, gate_point, 0, probes))
                continue;
            if (!tactical && !probes && wall_breached && world.tick % 20 == regiment.id.value % 20 &&
                BeginIngress(world, regiment, occupied_breaches, std::nullopt))
                continue;
            if (lining_up(regiment))
                continue;
            // A company waiting on a flank can be screened from the breach by an
            // exterior return. Use formation navigation to line up before sending files.
            if (gate_available && !approach_reserved) {
                const auto size = Footprint(regiment);
                for (const auto post : GateApproachPosts(fort, *gate_point, regiment)) {
                    if (!FormationTerrainFits(world, post, size) ||
                        UnitTerrainLimit(world, post.position, *gate_point, regiment.formation.body_radius_m) < 1.f ||
                        FindFormationRoute(nav, world, regiment, post).status != Status::Ok)
                        continue;
                    StageRegiment(world, regiment, post.position, post.yaw);
                    approach_reserved = true;
                    break;
                }
                if (approach_reserved)
                    continue;
            }
        }
        const float half_depth = .5f * Footprint(regiment).depth_m;
        auto depth = std::max(10.f, half_depth + 6.f);
        bool short_range = false;
        if (bow_range > 0.f) {
            depth = std::max(half_depth + fort.wall_half_thickness + 2.f,
                             std::clamp(.53f * bow_range, 6.f, 15.f));
            const auto post = side.Position(fort, -depth, lane);
            if (regiment.speed <= 0.f)
                continue;
            StageFootRegiment(world, nav, regiment, side, {post, side.yaw}, true, fort.castle_town);
            continue;
        }
        if (regiment.loose_skirmish) {
            const auto thrower = std::ranges::find_if(regiment.units, [&](UnitId id) {
                const auto &unit = *FindUnit(world, id);
                return unit.archer && unit.ranged_weapon == RangedWeapon::Javelin;
            });
            if (thrower != regiment.units.end()) {
                // Short-range throwers have to close on the parapet while keeping their ranks outside it.
                short_range = true;
                const auto &unit = *FindUnit(world, *thrower);
                depth = std::min(depth, std::max(half_depth + fort.wall_half_thickness + .5f,
                                                 .65f * BaseProjectileRange(unit)));
            }
        }
        StageFootRegiment(world, nav, regiment, side, {side.Position(fort, -depth, lane), side.yaw}, short_range);
    }
}
} // namespace battle
