#include "battle/DaykanGraph.h"
#include "battle/FortressSiege.h"
#include "doctest.h"
#include <algorithm>
#include <set>

using namespace battle;

namespace {
bool Reachable(const DaykanGraph &graph, const std::string &from, const std::string &to, bool west_open,
               bool elevated_only = false) {
    std::set<std::string> seen{from};
    std::vector<std::string> pending{from};
    while (!pending.empty()) {
        auto current = std::move(pending.back());
        pending.pop_back();
        if (current == to)
            return true;
        for (const auto &edge : graph.edges) {
            if ((west_open ? edge.west_open_state : edge.state) != DaykanGraphState::Open)
                continue;
            if (elevated_only && (edge.start.z == 0.f || edge.end.z == 0.f))
                continue;
            const auto &next = edge.from == current ? edge.to : edge.from;
            if ((edge.from == current || edge.to == current) && seen.insert(next).second)
                pending.push_back(next);
        }
    }
    return false;
}
}

TEST_CASE("fortress.daykan_graph_connects_overlap_at_a_curtain_corner") {
    const auto graph = BuildDaykanFortressGraph();
    const Vec3 west_socket{-50.f, 63.75f, 4.8f};
    const Vec3 north_socket{-48.75f, 65.f, 4.8f};
    const auto turn = std::ranges::find_if(graph.edges, [&](const auto &edge) {
        return edge.kind == "deck" && ((edge.start == west_socket && edge.end == north_socket) ||
                                      (edge.start == north_socket && edge.end == west_socket));
    });
    REQUIRE(turn != graph.edges.end());
    CHECK(turn->state == DaykanGraphState::Open);
    REQUIRE(turn->via.has_value());
    CHECK(*turn->via == Vec3{-50.f, 65.f, 4.8f});
}

TEST_CASE("fortress.daykan_graph_curtain_ring_is_reachable_above_ground") {
    const auto graph = BuildDaykanFortressGraph();
    const auto west = std::ranges::find_if(graph.nodes, [](const auto &node) {
        return node.position == Vec3{-50.f, -55.f, 4.8f};
    });
    REQUIRE(west != graph.nodes.end());
    for (const auto &node : graph.nodes) {
        if (node.position.z == 4.8f) {
            CAPTURE(node.id);
            REQUIRE(Reachable(graph, west->id, node.id, false, true));
        }
    }
}

TEST_CASE("fortress.daykan_graph_west_gate_controls_exterior_access") {
    const auto graph = BuildDaykanFortressGraph();
    const auto west = std::ranges::find_if(graph.edges, [](const auto &edge) {
        return edge.kind == "gate" && edge.start.y == -20.f && edge.start.x < -49.f;
    });
    REQUIRE(west != graph.edges.end());
    CHECK(west->state == DaykanGraphState::Closed);
    CHECK(west->west_open_state == DaykanGraphState::Open);
    CHECK_FALSE(Reachable(graph, west->from, west->to, false));
    CHECK(Reachable(graph, west->from, west->to, true));
    const auto citadel = std::ranges::find_if(graph.nodes, [](const auto &node) { return node.kind == "citadel"; });
    REQUIRE(citadel != graph.nodes.end());
    CHECK_FALSE(Reachable(graph, west->from, citadel->id, true));
}

TEST_CASE("fortress.daykan_graph_has_supported_stairs_and_disjoint_elevations") {
    const auto graph = BuildDaykanFortressGraph();
    World world;
    world.scenario.fortress = MarchFortressLayout({360, 260}, MarchTerrain::EasternDaykan);
    world.scenario.siege_segments = MarchFortressSegments(*world.scenario.fortress);
    world.siege_segments.resize(world.scenario.siege_segments.size(), {1});
    auto stairs = 0;
    auto ladders = 0;
    for (const auto &edge : graph.edges) {
        if (edge.kind == "deck") {
            CHECK(edge.start.z == edge.end.z);
            const auto first_end = edge.via.value_or(edge.end);
            CHECK(FortressDeckMeleePath(world, edge.start, first_end));
            if (edge.via)
                CHECK(FortressDeckMeleePath(world, *edge.via, edge.end));
        } else if (edge.kind == "stair") {
            ++stairs;
            CHECK(edge.state == DaykanGraphState::Open);
            CHECK(edge.start.z == 0.f);
            CHECK(edge.end.z == 4.8f);
            CHECK(FortressDeckMeleePath(world, edge.end, edge.end));
        } else if (edge.kind == "ladder") {
            ++ladders;
            CHECK(edge.start.z < edge.end.z);
            CHECK(FortressDeckMeleePath(world, edge.end, edge.end));
            if (edge.start.z > 0.f)
                CHECK(FortressDeckMeleePath(world, edge.start, edge.start));
        }
    }
    CHECK(stairs == 3);
    CHECK(ladders >= 20);
}

TEST_CASE("fortress.daykan_graph_identifiers_are_unique_and_reproducible") {
    const auto first = BuildDaykanFortressGraph();
    const auto second = BuildDaykanFortressGraph();
    REQUIRE(first.nodes.size() == second.nodes.size());
    REQUIRE(first.edges.size() == second.edges.size());
    REQUIRE(first.nodes.size() > 60);
    REQUIRE(first.edges.size() > 60);
    std::set<std::string> node_ids, edge_ids;
    for (size_t i = 0; i < first.nodes.size(); ++i) {
        CHECK(node_ids.insert(first.nodes[i].id).second);
        CHECK(first.nodes[i].id == second.nodes[i].id);
    }
    for (size_t i = 0; i < first.edges.size(); ++i) {
        const auto &edge = first.edges[i];
        CHECK(edge_ids.insert(edge.id).second);
        CHECK(edge.id == second.edges[i].id);
        CHECK(node_ids.count(edge.from) == 1);
        CHECK(node_ids.count(edge.to) == 1);
        if (edge.kind == "breach" || edge.kind == "siege_ladder" || edge.kind == "siege_tower")
            CHECK(edge.state == DaykanGraphState::Hypothetical);
    }
}
