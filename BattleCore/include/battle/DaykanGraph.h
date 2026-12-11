#pragma once

#include "MarchMission.h"
#include <string>

namespace battle {

struct DaykanGraphArea {
    std::string id, kind;
    Vec3 min, max;
    float elevation{};
    std::string segment_id;
};

struct DaykanGraphSegment {
    std::string id, kind;
    Vec3 from, to;
    float elevation{}, half_width{};
};

struct DaykanGraphNode {
    std::string id, kind, label;
    Vec3 position;
    std::string segment_id, deck_id;
    Vec3 min, max;
    size_t cell_count{};
};

enum class DaykanGraphState { Open, Closed, Hypothetical };

struct DaykanGraphEdge {
    std::string id, kind, from, to, label;
    Vec3 start, end;
    DaykanGraphState state{}, west_open_state{};
    std::string segment_id;
    std::optional<std::array<Vec3, 2>> roof_lip;
    std::optional<Vec3> via;
};

struct DaykanGraph {
    MarchField field;
    std::vector<DaykanGraphSegment> segments;
    std::vector<DaykanGraphArea> areas, decks;
    std::vector<DaykanGraphNode> nodes;
    std::vector<DaykanGraphEdge> edges;
};

// Stock Eastern Daykan. The second view opens only the western outer gate.
DaykanGraph BuildDaykanFortressGraph();

// A negative result leaves the decision to exact navigation, including custom geometry.
bool DaykanGroundDisconnected(const World &, Vec3 start, Vec3 goal);

} // namespace battle
