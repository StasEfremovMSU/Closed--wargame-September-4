#include "battle/DaykanGraph.h"

#include "LocalMelee.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <string_view>

namespace battle {
namespace {
constexpr MarchField Field{360, 260};
constexpr auto Terrain = MarchTerrain::EasternDaykan;
constexpr float GroundClearance = .002f;
constexpr size_t NoNode = size_t(-1);
using State = DaykanGraphState;

Vec3 Center(const Obstacle &area, float elevation = 0.f) {
    return {std::midpoint(area.min_x, area.max_x), std::midpoint(area.min_y, area.max_y), elevation};
}

std::string Id(std::string_view kind, size_t index) {
    return std::string(kind) + "-" + std::to_string(index + 1);
}

DaykanGraphArea Area(std::string id, std::string kind, const Obstacle &bounds, float elevation = 0.f,
                     std::string segment_id = {}) {
    return {std::move(id), std::move(kind), {bounds.min_x, bounds.min_y}, {bounds.max_x, bounds.max_y},
            elevation, std::move(segment_id)};
}

DaykanGraphSegment Segment(std::string id, std::string kind, const Obstacle &bounds, float elevation,
                           bool along_x) {
    const auto center = Center(bounds);
    return {std::move(id), std::move(kind),
            along_x ? Vec3{bounds.min_x, center.y} : Vec3{center.x, bounds.min_y},
            along_x ? Vec3{bounds.max_x, center.y} : Vec3{center.x, bounds.max_y},
            elevation, along_x ? center.y - bounds.min_y : center.x - bounds.min_x};
}

bool LongAxisX(const Obstacle &bounds) {
    return bounds.max_x - bounds.min_x > bounds.max_y - bounds.min_y;
}

bool Inside(const DaykanGraphArea &area, Vec3 point) {
    constexpr float EdgeTolerance = .00001f;
    if (point.x < area.min.x - EdgeTolerance || point.x > area.max.x + EdgeTolerance ||
        point.y < area.min.y - EdgeTolerance || point.y > area.max.y + EdgeTolerance ||
        std::abs(point.z - area.elevation) > EdgeTolerance)
        return false;
    if (area.kind != "round_tower")
        return true;
    const Vec3 delta{point.x - std::midpoint(area.min.x, area.max.x),
                     point.y - std::midpoint(area.min.y, area.max.y)};
    const float radius = (area.max.x - area.min.x) * .5f;
    return Dot(delta, delta) <= radius * radius;
}

// An axis-aligned arrangement of the exact collision bounds. Each open rectangle has
// homogeneous occupancy. Adjacent cells share a side, so a corner touch joins nothing.
class GroundRegions {
public:
    explicit GroundRegions(const World &world, DaykanGraph &graph, float clearance = GroundClearance,
                           float margin = 0.f)
        : xs_{-Field.HalfWidth() - margin, Field.HalfWidth() + margin},
          ys_{-Field.HalfHeight() - margin, Field.HalfHeight() + margin} {
        std::vector<Obstacle> blocked;
        for (auto box : world.scenario.obstacles) {
            if (!TerrainBlocksMovement(box))
                continue;
            box.min_x = std::max(xs_.front(), box.min_x - clearance);
            box.max_x = std::min(xs_[1], box.max_x + clearance);
            box.min_y = std::max(ys_.front(), box.min_y - clearance);
            box.max_y = std::min(ys_[1], box.max_y + clearance);
            if (box.min_x >= box.max_x || box.min_y >= box.max_y)
                continue;
            blocked.push_back(box);
            xs_.insert(xs_.end(), {box.min_x, box.max_x});
            ys_.insert(ys_.end(), {box.min_y, box.max_y});
        }
        SortUnique(xs_);
        SortUnique(ys_);
        columns_ = xs_.size() - 1;
        const size_t rows = ys_.size() - 1;
        owners_.assign(columns_ * rows, NoNode);
        for (const auto &box : blocked)
            for (size_t y = AxisIndex(ys_, box.min_y); y < AxisIndex(ys_, box.max_y); ++y)
                for (size_t x = AxisIndex(xs_, box.min_x); x < AxisIndex(xs_, box.max_x); ++x)
                    owners_[y * columns_ + x] = Blocked;

        for (size_t seed = 0; seed < owners_.size(); ++seed)
            if (owners_[seed] == NoNode)
                AppendRegion(graph, seed, rows, *world.scenario.fortress);

        const auto flags = MarchFortressRallyFlags(*world.scenario.fortress);
        const std::array anchors{Vec3{-75.f, -20.f}, flags.at(1), flags.at(0)};
        for (const auto anchor : anchors) {
            if (const auto region = At(anchor); region != NoNode) {
                auto &node = graph.nodes[region];
                node.position = anchor;
                node.label = GroundLabel(node.kind);
            }
        }
        for (auto &node : graph.nodes)
            if (node.label.empty())
                node.label = std::string(GroundLabel(node.kind)) + " pocket";
    }

    size_t At(Vec3 point) const {
        if (point.x < xs_.front() || point.x >= xs_.back() ||
            point.y < ys_.front() || point.y >= ys_.back())
            return NoNode;
        const auto owner = owners_[AxisIndex(ys_, point.y) * columns_ + AxisIndex(xs_, point.x)];
        return owner == Blocked ? NoNode : owner;
    }

private:
    static constexpr size_t Blocked = NoNode - 1;

    static void SortUnique(std::vector<float> &axis) {
        std::ranges::sort(axis);
        axis.erase(std::unique(axis.begin(), axis.end()), axis.end());
    }

    static size_t AxisIndex(const std::vector<float> &axis, float value) {
        return size_t(std::upper_bound(axis.begin(), axis.end(), value) - axis.begin() - 1);
    }

    static std::string_view GroundLabel(std::string_view kind) {
        if (kind == "citadel")
            return "Citadel courtyard";
        if (kind == "courtyard")
            return "Outer town";
        return "Exterior";
    }

    void AppendRegion(DaykanGraph &graph, size_t seed, size_t rows, const MarchFortress &fort) {
        const size_t index = graph.nodes.size();
        auto &node = graph.nodes.emplace_back();
        node.id = Id("ground", index);
        node.min = {Field.HalfWidth(), Field.HalfHeight()};
        node.max = {-Field.HalfWidth(), -Field.HalfHeight()};
        std::vector<size_t> cells{seed};
        owners_[seed] = index;
        const auto enqueue = [&](size_t cell) {
            if (owners_[cell] == NoNode) {
                owners_[cell] = index;
                cells.push_back(cell);
            }
        };
        float largest_cell = 0.f;
        for (size_t i = 0; i < cells.size(); ++i) {
            const size_t cell = cells[i];
            const size_t x = cell % columns_, y = cell / columns_;
            node.min.x = std::min(node.min.x, xs_[x]);
            node.min.y = std::min(node.min.y, ys_[y]);
            node.max.x = std::max(node.max.x, xs_[x + 1]);
            node.max.y = std::max(node.max.y, ys_[y + 1]);
            const float area = (xs_[x + 1] - xs_[x]) * (ys_[y + 1] - ys_[y]);
            if (area > largest_cell) {
                largest_cell = area;
                node.position = {std::midpoint(xs_[x], xs_[x + 1]), std::midpoint(ys_[y], ys_[y + 1])};
            }
            if (x != 0)
                enqueue(cell - 1);
            if (x + 1 != columns_)
                enqueue(cell + 1);
            if (y != 0)
                enqueue(cell - columns_);
            if (y + 1 != rows)
                enqueue(cell + columns_);
        }
        node.cell_count = cells.size();
        const auto delta = node.position - fort.center;
        node.kind = std::abs(delta.x) < fort.half_width && std::abs(delta.y) < fort.half_height ? "citadel" :
                    InDaykanOuterCurtain(fort, node.position) ? "courtyard" : "exterior";
    }

    std::vector<float> xs_, ys_;
    std::vector<size_t> owners_;
    size_t columns_{};
};

std::string_view LotKind(MarchFortressLotKind kind) {
    switch (kind) {
    case MarchFortressLotKind::Road: return "road";
    case MarchFortressLotKind::TiledHouse:
    case MarchFortressLotKind::SlateHouse: return "building";
    case MarchFortressLotKind::Keep: return "keep";
    case MarchFortressLotKind::Curtain: return "wall";
    case MarchFortressLotKind::RoundTower: return "tower";
    }
    return {};
}

std::string_view DeckKind(MarchFortressDeckKind kind) {
    switch (kind) {
    case MarchFortressDeckKind::Rampart: return "rampart";
    case MarchFortressDeckKind::Passage: return "passage";
    case MarchFortressDeckKind::SquareTower: return "square_tower";
    case MarchFortressDeckKind::RoundTower: return "round_tower";
    case MarchFortressDeckKind::Gatehouse: return "gatehouse";
    case MarchFortressDeckKind::Keep: return "keep";
    }
    return {};
}

void AppendDeck(DaykanGraph &graph, std::string kind, Vec3 center, const Obstacle &bounds,
                std::string segment_id) {
    auto deck = Area("deck-" + segment_id, kind, bounds, center.z, segment_id);
    const bool floor = kind == "rampart" || kind == "passage";
    graph.nodes.push_back({"node-" + deck.id, floor ? "deck" : "roof", std::move(kind), center,
                           deck.segment_id, deck.id, deck.min, deck.max});
    graph.decks.push_back(std::move(deck));
}

void AppendDecks(DaykanGraph &graph, const World &world) {
    const auto &fort = *world.scenario.fortress;
    const auto &segments = world.scenario.siege_segments;
    const auto citadel_gate = FortressGateSegment(world);
    const auto outer_gate = FortressOuterGateSegment(world);
    for (size_t i = 0; i < segments.size(); ++i) {
        const auto &spec = segments[i];
        const bool wall = spec.kind == SiegeSegmentKind::Wall;
        const float elevation = wall ? fort.walk_height : MarchFortressGateWalkHeight(fort);
        const auto id = Id("siege", i);
        const bool along_x = i + 1 == citadel_gate || i + 1 == outer_gate ? false : LongAxisX(spec.bounds);
        graph.segments.push_back(Segment(id, wall ? "wall" : "gate", spec.bounds, elevation, along_x));
        if (wall)
            AppendDeck(graph, "rampart", Center(spec.bounds, elevation), spec.bounds, id);
        else if (spec.kind == SiegeSegmentKind::Gate)
            AppendDeck(graph, "gatehouse", Center(spec.bounds, elevation), MarchFortressGatehouse(fort), id);
    }
    const auto towers = MarchFortressTowers(fort);
    const auto radius = MarchRoundTowerGalleryRadius(fort);
    const auto half = MarchFortressTowerHalfWidth(fort);
    for (size_t i = 0; i < towers.size(); ++i) {
        const auto p = towers[i];
        const Vec3 center{p.x, p.y, MarchFortressTowerWalkHeight(fort)};
        const auto id = Id("citadel-tower", i);
        graph.segments.push_back(Segment(id, "tower", {p.x - half, p.y - half, p.x + half, p.y + half},
                                         center.z, true));
        AppendDeck(graph, "round_tower", center, {p.x - radius, p.y - radius, p.x + radius, p.y + radius}, id);
    }
    const auto decks = MarchAuxiliaryFortressDecks(fort);
    for (size_t i = 0; i < decks.size(); ++i) {
        const auto &[kind, center, half_extent, yaw] = decks[i];
        const Obstacle bounds{center.x - half_extent.x, center.y - half_extent.y,
                              center.x + half_extent.x, center.y + half_extent.y};
        auto id = Id("curtain", i);
        const auto gate = kind == MarchFortressDeckKind::Gatehouse ? SiegeSegmentAt(world, center) : 0u;
        if (gate) {
            id = Id("siege", gate - 1);
        } else {
            const bool tower = kind == MarchFortressDeckKind::RoundTower || kind == MarchFortressDeckKind::SquareTower;
            graph.segments.push_back(Segment(id, tower ? "tower" : "wall", bounds, center.z, LongAxisX(bounds)));
        }
        AppendDeck(graph, std::string(DeckKind(kind)), center, bounds, id);
    }
}

void AppendAreas(DaykanGraph &graph, const World &world) {
    const auto &fort = *world.scenario.fortress;
    const auto &specs = world.scenario.siege_segments;
    for (size_t i = 0; i < specs.size(); ++i) {
        const auto &segment = graph.segments[i];
        graph.areas.push_back(Area(Id("area", graph.areas.size()), segment.kind, specs[i].bounds,
                                   segment.elevation, segment.id));
    }
    for (const auto &pier : MarchFortressGatePiers(fort))
        graph.areas.push_back(Area(Id("area", graph.areas.size()), "wall", pier, MarchFortressGateWalkHeight(fort)));
    const float half = MarchFortressTowerHalfWidth(fort);
    for (const auto p : MarchFortressTowers(fort))
        graph.areas.push_back(Area(Id("area", graph.areas.size()), "tower",
                                   {p.x - half, p.y - half, p.x + half, p.y + half},
                                   MarchFortressTowerWalkHeight(fort)));
    for (const auto &lot : MarchFortressLots(Terrain, Field))
        graph.areas.push_back(Area(Id("area", graph.areas.size()), std::string(LotKind(lot.kind)), lot.bounds));
}

void Connect(DaykanGraph &graph, std::string id, std::string kind, size_t from, size_t to, Vec3 start, Vec3 end,
             State state = State::Open, State west_open_state = State::Open, std::string label = {},
             std::string segment_id = {}, std::optional<std::array<Vec3, 2>> roof_lip = {},
             std::optional<Vec3> via = {}) {
    if (from != NoNode && to != NoNode && from != to)
        graph.edges.push_back({std::move(id), std::move(kind), graph.nodes[from].id, graph.nodes[to].id,
                               std::move(label), start, end, state, west_open_state, std::move(segment_id), roof_lip, via});
}

void AppendGroundPortals(DaykanGraph &graph, const World &world, const GroundRegions &ground) {
    const auto &specs = world.scenario.siege_segments;
    const auto west = FortressOuterGateSegment(world);
    const auto citadel = FortressGateSegment(world);
    for (size_t i = 0; i < specs.size(); ++i) {
        const auto &spec = specs[i];
        const bool gate = spec.kind != SiegeSegmentKind::Wall;
        const bool x_normal = i + 1 == citadel || i + 1 == west || (!gate && !LongAxisX(spec.bounds));
        const auto center = Center(spec.bounds);
        const Vec3 offset = x_normal ? Vec3{center.x - spec.bounds.min_x + .25f, 0.f}
                                     : Vec3{0.f, center.y - spec.bounds.min_y + .25f};
        const auto start = center - offset, end = center + offset;
        const auto from = ground.At(start), to = ground.At(end);
        if (from == NoNode || to == NoNode || from == to)
            continue;
        // Solve the sweep with just this opening cut out of stock collision geometry.
        World opening;
        opening.scenario.obstacles = world.scenario.obstacles;
        std::erase(opening.scenario.obstacles, spec.bounds);
        if (UnitTerrainLimit(opening, start, end, GroundClearance) < 1.f)
            continue;
        const auto segment = Id("siege", i);
        const auto label = !gate ? "Possible wall breach" : i + 1 == citadel ? "Citadel west gate" :
                           i + 1 == west ? "Outer west gate" : "Outer north gate";
        Connect(graph, (gate ? "gate-" : "breach-") + segment, gate ? "gate" : "breach",
                from, to, start, end, gate ? State::Closed : State::Hypothetical,
                i + 1 == west ? State::Open : gate ? State::Closed : State::Hypothetical, label, segment);
    }
}

void AppendDeckLinks(DaykanGraph &graph, const World &world, const GroundRegions &ground, size_t first_deck) {
    for (size_t a = 0; a < graph.decks.size(); ++a) {
        for (size_t b = a + 1; b < graph.decks.size(); ++b) {
            const auto &left = graph.decks[a];
            const auto &right = graph.decks[b];
            constexpr float Epsilon = .00001f;
            if (left.elevation != right.elevation || left.min.x > right.max.x + Epsilon ||
                left.max.x + Epsilon < right.min.x || left.min.y > right.max.y + Epsilon ||
                left.max.y + Epsilon < right.min.y)
                continue;
            const auto from = first_deck + a, to = first_deck + b;
            const auto start = graph.nodes[from].position, end = graph.nodes[to].position;
            std::optional<Vec3> via;
            if (!FortressDeckMeleePath(world, start, end)) {
                // Perpendicular sockets need a turn inside their overlap. Keep the
                // turn on the walk centrelines where their intersection fits.
                const Vec3 min{std::max(left.min.x, right.min.x), std::max(left.min.y, right.min.y)};
                const Vec3 max{std::min(left.max.x, right.max.x), std::min(left.max.y, right.max.y)};
                if (min.x > max.x || min.y > max.y)
                    continue;
                const auto left_size = left.max - left.min, right_size = right.max - right.min;
                const Vec3 turn{std::clamp(left_size.x < right_size.x ? start.x : end.x, min.x, max.x),
                                std::clamp(left_size.y < right_size.y ? start.y : end.y, min.y, max.y), start.z};
                if (!Inside(left, turn) || !Inside(right, turn) ||
                    !FortressDeckMeleePath(world, start, turn) || !FortressDeckMeleePath(world, turn, end))
                    continue;
                via = turn;
            }
            Connect(graph, "walk-" + left.segment_id + "-" + right.segment_id, "deck", from, to, start, end,
                    State::Open, State::Open, {}, {}, {}, via);
        }
    }

    const auto DeckAt = [&](Vec3 point) {
        for (size_t i = 0; i < graph.decks.size(); ++i)
            if (Inside(graph.decks[i], point) && FortressDeckMeleePath(world, graph.nodes[first_deck + i].position, point))
                return first_deck + i;
        return NoNode;
    };
    const auto &fort = *world.scenario.fortress;
    for (size_t i = 0; i < fort.ladder_feet.size(); ++i)
        Connect(graph, Id("citadel-ladder", i), "ladder", ground.At(fort.ladder_feet[i]),
                DeckAt(fort.ladder_tops[i]), fort.ladder_feet[i], fort.ladder_tops[i],
                State::Open, State::Open, "Citadel wall ladder");

    const auto stairs = FortressGroundStairs(fort);
    for (size_t i = 0; i < stairs.size(); ++i) {
        const auto [lower, upper] = stairs[i];
        Connect(graph, Id("stair", i), "stair", ground.At(lower), DeckAt(upper), lower, upper,
                State::Open, State::Open, "Curtain stair");
    }
    const auto ladders = FortressRoofLadderPaths(fort);
    for (size_t i = 0; i < ladders.size(); ++i) {
        const auto &[lower, upper, lip] = ladders[i];
        Connect(graph, Id("roof-ladder", i), "ladder", DeckAt(lower), DeckAt(upper), lower, upper,
                State::Open, State::Open, "Roof ladder", {}, lip);
    }

    // Authored landing lanes in FortressEquipment.cpp. The anchors describe where
    // the link could connect after emplacement, with no standing equipment assumed.
    for (const float lane : {-30.f, -10.f, -55.f, 17.f, 29.f, 52.f}) {
        const Vec3 landing{-50.f, lane, SiegeTowerBridgeHeightM};
        const Vec3 foot{landing.x - SiegeExteriorLadderRunM, lane, 0.f};
        Connect(graph, "siege-ladder-" + std::to_string(int(lane)), "siege_ladder",
                ground.At(foot), DeckAt(landing), foot, landing, State::Hypothetical, State::Hypothetical,
                "Potential emplaced siege ladder");
    }
    for (const float lane : {-35.f, -5.f}) {
        const Vec3 landing{-50.f, lane, SiegeTowerBridgeHeightM};
        // One of TowerEntry's stock wheel-side boarding points at the dock.
        const Vec3 entry{landing.x - SiegeTowerBridgeReachM - 1.32f, lane + 2.88f, 0.f};
        Connect(graph, "siege-tower-" + std::to_string(int(lane)), "siege_tower",
                ground.At(entry), DeckAt(landing), entry, landing, State::Hypothetical, State::Hypothetical,
                "Potential deployed siege tower");
    }
}
} // namespace

bool DaykanGroundDisconnected(const World &world, Vec3 start, Vec3 goal) {
    const auto &scenario = world.scenario;
    if (!scenario.fortress || !scenario.fortress->castle_town || start.z != 0.f || goal.z != 0.f ||
        !std::isfinite(start.x) || !std::isfinite(start.y) || !std::isfinite(goal.x) || !std::isfinite(goal.y))
        return false;

    struct StockGeometry {
        MarchFortress fort = MarchFortressLayout(Field, Terrain);
        std::vector<SiegeSegmentSpec> sections = MarchFortressSegments(fort);
        std::vector<Obstacle> barriers = MarchObstacles(Terrain, Field);
        std::vector<size_t> barrier_sections;

        StockGeometry() {
            for (const auto &barrier : barriers) {
                const auto part = std::ranges::find(sections, barrier, &SiegeSegmentSpec::bounds);
                barrier_sections.push_back(size_t(part - sections.begin()));
            }
        }
    };
    static const StockGeometry stock;
    if (*scenario.fortress != stock.fort || world.siege_segments.size() != stock.sections.size() ||
        !std::ranges::equal(scenario.siege_segments, stock.sections, [](const auto &a, const auto &b) {
            return a.kind == b.kind && a.bounds == b.bounds;
        }))
        return false;

    // Validate the active obstacle list as well as the damage bits. Mission variants
    // can supply different collision even when their architectural layout is stock.
    auto active = scenario.obstacles.begin();
    const auto next_barrier = [&] {
        active = std::find_if(active, scenario.obstacles.end(), TerrainBlocksMovement);
    };
    next_barrier();
    for (size_t i = 0; i < stock.barriers.size(); ++i) {
        const auto section = stock.barrier_sections[i];
        if (section < stock.sections.size() && !world.siege_segments[section].remaining_hits)
            continue;
        if (active == scenario.obstacles.end() || *active != stock.barriers[i])
            return false;
        ++active;
        next_barrier();
    }
    if (active != scenario.obstacles.end())
        return false;

    // A compact rectangular arrangement uses point clearance, so a connected
    // result still needs the formation's exact path search. All live openings
    // contribute together, including adjacent wall bays that share a new route.
    struct Topology {
        std::vector<bool> intact;
        std::optional<GroundRegions> regions;
    };
    thread_local Topology topology;
    if (!topology.regions || !std::ranges::equal(topology.intact, world.siege_segments, std::ranges::equal_to{},
                           std::identity{}, [](const auto &part) { return part.remaining_hits != 0; })) {
        DaykanGraph graph;
        topology.regions.emplace(world, graph, 0.f, 1.f);
        topology.intact.assign(stock.sections.size(), false);
        for (size_t i = 0; i < topology.intact.size(); ++i)
            topology.intact[i] = world.siege_segments[i].remaining_hits != 0;
    }
    const auto origin = topology.regions->At(start);
    const auto destination = topology.regions->At(goal);
    return origin != NoNode && destination != NoNode && origin != destination;
}

DaykanGraph BuildDaykanFortressGraph() {
    World world;
    world.scenario.fortress = MarchFortressLayout(Field, Terrain);
    world.scenario.obstacles = MarchTerrainAreas(Terrain, Field);
    world.scenario.siege_segments = MarchFortressSegments(*world.scenario.fortress);
    world.siege_segments.resize(world.scenario.siege_segments.size(), {1});

    DaykanGraph graph;
    graph.field = Field;
    const GroundRegions regions(world, graph);
    const size_t first_deck = graph.nodes.size();
    AppendDecks(graph, world);
    AppendAreas(graph, world);
    AppendGroundPortals(graph, world, regions);
    AppendDeckLinks(graph, world, regions, first_deck);
    return graph;
}
} // namespace battle
