#include "battle/DaykanGraph.h"
#include "json.hpp"

#include <fstream>
#include <iostream>

namespace {
using nlohmann::json;

json Point(battle::Vec3 p) {
    return {{"x", p.x}, {"y", p.y}};
}

json Position(battle::Vec3 p) {
    return {{"x", p.x}, {"y", p.y}, {"z", p.z}};
}

const char *State(battle::DaykanGraphState state) {
    switch (state) {
    case battle::DaykanGraphState::Open: return "open";
    case battle::DaykanGraphState::Closed: return "closed";
    case battle::DaykanGraphState::Hypothetical: return "hypothetical";
    }
    return "unknown";
}

json Areas(const std::vector<battle::DaykanGraphArea> &areas) {
    auto result = json::array();
    for (const auto &area : areas) {
        json item{{"id", area.id}, {"kind", area.kind}, {"min", Point(area.min)}, {"max", Point(area.max)},
                  {"elevation", area.elevation}};
        if (!area.segment_id.empty())
            item["segment_id"] = area.segment_id;
        result.push_back(std::move(item));
    }
    return result;
}

json Export(const battle::DaykanGraph &graph) {
    auto segments = json::array();
    for (const auto &segment : graph.segments)
        segments.push_back({{"id", segment.id}, {"kind", segment.kind}, {"from", Point(segment.from)},
                            {"to", Point(segment.to)}, {"elevation", segment.elevation},
                            {"half_width", segment.half_width}});
    auto nodes = json::array();
    for (const auto &node : graph.nodes) {
        json item{{"id", node.id}, {"kind", node.kind}, {"label", node.label},
                  {"position", Position(node.position)}};
        if (node.cell_count) {
            item["min"] = Point(node.min);
            item["max"] = Point(node.max);
            item["cell_count"] = node.cell_count;
        }
        if (!node.segment_id.empty())
            item["segment_id"] = node.segment_id;
        if (!node.deck_id.empty())
            item["deck_id"] = node.deck_id;
        nodes.push_back(std::move(item));
    }
    auto edges = json::array();
    for (const auto &edge : graph.edges) {
        json item{{"id", edge.id}, {"kind", edge.kind}, {"from", edge.from}, {"to", edge.to},
                  {"start", Position(edge.start)}, {"end", Position(edge.end)},
                  {"state", State(edge.state)}, {"west_open_state", State(edge.west_open_state)}};
        if (!edge.label.empty())
            item["label"] = edge.label;
        if (!edge.segment_id.empty())
            item["segment_id"] = edge.segment_id;
        if (edge.roof_lip)
            item["roof_lip"] = {Position(edge.roof_lip->front()), Position(edge.roof_lip->back())};
        if (edge.via)
            item["via"] = Position(*edge.via);
        edges.push_back(std::move(item));
    }

    return {{"schema_version", 1},
            {"map", {{"id", "eastern_daykan"}, {"width", graph.field.width_m}, {"height", graph.field.height_m}}},
            {"geometry", {{"segments", std::move(segments)}, {"areas", Areas(graph.areas)}, {"decks", Areas(graph.decks)}}},
            {"nodes", std::move(nodes)}, {"edges", std::move(edges)}};
}
} // namespace

int main(int argc, char **argv) {
    if (argc > 2) {
        std::cerr << "Usage: battle_daykan_graph [output.json]\n";
        return 2;
    }
    std::ofstream file;
    if (argc == 2) {
        file.open(argv[1], std::ios::binary);
        if (!file) {
            std::cerr << "Cannot open output file: " << argv[1] << '\n';
            return 1;
        }
    }
    auto &output = argc == 2 ? static_cast<std::ostream &>(file) : std::cout;
    output << Export(battle::BuildDaykanFortressGraph()).dump(2) << '\n';
    output.flush();
    if (argc == 2)
        file.close();
    if (!output) {
        std::cerr << "Cannot write graph JSON\n";
        return 1;
    }
}
