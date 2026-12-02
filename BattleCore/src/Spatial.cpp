#include "battle/Spatial.h"
#include "battle/command/Services.h"
#include <limits>
namespace battle {
namespace {
constexpr int64_t CellLimit = 1000000000;
int64_t Cell(double x, float scale) {
    return int64_t(std::clamp(std::floor(x / scale), -double(CellLimit), double(CellLimit)));
}
uint64_t Key(int64_t x, int64_t y) {
    return (uint64_t(uint32_t(x)) << 32) | uint32_t(y);
}
} // namespace
void SpatialIndex::Rebuild(std::span<const UnitPosition> input) {
    all_.assign(input.begin(), input.end());
    cells_.clear();
    unbounded_cells_ = false;
    if (!std::isfinite(cell_m_) || cell_m_ <= 0)
        return;
    for (size_t i = 0; i < all_.size(); ++i)
        if (Finite(all_[i].position)) {
            auto x = Cell(all_[i].position.x, cell_m_), y = Cell(all_[i].position.y, cell_m_);
            unbounded_cells_ |= std::abs(x) == CellLimit || std::abs(y) == CellLimit;
            cells_[Key(x, y)].push_back(i);
        }
}
std::optional<NearestEnemy> SpatialIndex::FindNearestEnemy(Vec3 p, float radius, int32_t team,
                                                           uint64_t *checks,
                                                           std::span<const Obstacle> cover,
                                                           const TerrainHill *hill) const {
    if (!Finite(p) || !std::isfinite(radius) || radius < 0 || !std::isfinite(cell_m_) ||
        cell_m_ <= 0)
        return {};
    std::optional<NearestEnemy> result;
    float best = radius;
    double radius2 = double(radius) * radius;
    auto consider = [&](const UnitPosition &point) {
        if (checks)
            ++*checks;
        if (point.team == team)
            return;
        auto d = point.position - p;
        double squared = double(d.x) * d.x + double(d.y) * d.y + double(d.z) * d.z;
        if (!(squared <= radius2))
            return;
        float distance = Length(d);
        if ((!result || distance < best || (distance == best && point.id < result->id)) &&
            (cover.empty() || command::HasLineOfSight(p, point.position, cover)) &&
            (!hill || HillHasLineOfSight(*hill, p, point.position))) {
            best = distance;
            result = NearestEnemy{point.id, point.payload_index, distance};
        }
    };
    auto x0 = Cell(p.x - radius, cell_m_), x1 = Cell(p.x + radius, cell_m_),
         y0 = Cell(p.y - radius, cell_m_), y1 = Cell(p.y + radius, cell_m_);
    auto cx = Cell(p.x, cell_m_), cy = Cell(p.y, cell_m_);
    if (unbounded_cells_ || std::abs(cx) == CellLimit || std::abs(cy) == CellLimit ||
        double(x1 - x0 + 1) * double(y1 - y0 + 1) > 100000) {
        for (const auto &point : all_)
            consider(point);
        return result;
    }
    // Round positive bounds toward zero, then use the same float norm as targeting.
    // Prune strictly farther cells only: equal rounded distances still need ID ties.
    auto lower = [](double d) { return std::nextafter(float(std::max(0.0, d)), 0.f); };
    auto visit = [&](int64_t x, int64_t y) {
        if (x < x0 || x > x1 || y < y0 || y > y1)
            return;
        const auto cell = cells_.find(Key(x, y));
        if (cell == cells_.end())
            return;
        double minx = double(x) * cell_m_, maxx = double(x + 1) * cell_m_,
               miny = double(y) * cell_m_, maxy = double(y + 1) * cell_m_;
        Vec3 bound{lower(std::max(minx - double(p.x), double(p.x) - maxx)),
                   lower(std::max(miny - double(p.y), double(p.y) - maxy)), 0};
        if (Length(bound) > best)
            return;
        for (auto i : cell->second)
            consider(all_[i]);
    };
    int64_t last = std::max({cx - x0, x1 - cx, cy - y0, y1 - cy});
    for (int64_t ring = 0; ring <= last; ++ring) {
        if (!ring)
            visit(cx, cy);
        else {
            for (int64_t d = -ring; d <= ring; ++d) {
                visit(cx + d, cy - ring);
                visit(cx + d, cy + ring);
            }
            for (int64_t d = -ring + 1; d < ring; ++d) {
                visit(cx - ring, cy + d);
                visit(cx + ring, cy + d);
            }
        }
        double outside = std::min(
            {double(p.x) - double(cx - ring) * cell_m_, double(cx + ring + 1) * cell_m_ - p.x,
             double(p.y) - double(cy - ring) * cell_m_, double(cy + ring + 1) * cell_m_ - p.y});
        if (Length({lower(outside), 0, 0}) > best)
            break;
    }
    return result;
}
std::vector<UnitId> SpatialIndex::QueryRadius(Vec3 p, float radius) const {
    std::vector<UnitId> out;
    QueryRadiusInto(p, radius, out);
    return out;
}
void SpatialIndex::QueryRadiusInto(Vec3 p, float radius, std::vector<UnitId> &out) const {
    QueryRadiusValuesInto(p, radius, out, [](const UnitPosition &point) { return point.id; });
}
void SpatialIndex::QueryRadiusPayloadsInto(Vec3 p, float radius, std::vector<size_t> &out,
                                           std::optional<int32_t> excluded_team) const {
    QueryRadiusValuesInto(p, radius, out, [](const UnitPosition &point) { return point.payload_index; },
                          excluded_team);
}
void SpatialIndex::QueryRadiusPayloadsUnorderedInto(Vec3 p, float radius,
                                                    std::vector<size_t> &out) const {
    QueryRadiusValuesInto(p, radius, out, [](const UnitPosition &point) { return point.payload_index; },
                          {}, false);
}
void SpatialIndex::QuerySegmentPayloadsInto(Vec3 a, Vec3 b, float padding, std::vector<size_t> &out) const {
    out.clear();
    if (cells_.empty() || !Finite(a) || !Finite(b) || !std::isfinite(padding) || padding < 0)
        return;

    // Scan along the dominant axis so each cell column covers a short section of the segment.
    const bool swapped_axes = std::abs(double(b.y) - a.y) > std::abs(double(b.x) - a.x);
    if (swapped_axes) {
        std::swap(a.x, a.y);
        std::swap(b.x, b.y);
    }
    if (a.x > b.x)
        std::swap(a, b);
    const double ax = a.x, ay = a.y, bx = b.x, by = b.y;
    const double dx = bx - ax, dy = by - ay;
    const double determinant = ax * by - ay * bx;
    const double radius = padding, radius2 = radius * radius;
    const double line_limit = radius2 * (dx * dx + dy * dy);
    auto consider = [&](const UnitPosition &point) {
        const double x = swapped_axes ? point.position.y : point.position.x;
        const double y = swapped_axes ? point.position.x : point.position.y;
        const double from_ax = x - ax, from_ay = y - ay;
        const double from_bx = x - bx, from_by = y - by;
        bool inside;
        if (from_ax * dx + from_ay * dy <= 0)
            inside = from_ax * from_ax + from_ay * from_ay <= radius2;
        else if (from_bx * dx + from_by * dy >= 0)
            inside = from_bx * from_bx + from_by * from_by <= radius2;
        else {
            // The line equation preserves small offsets even when the endpoints are far away.
            const double cross = dx * y - dy * x + determinant;
            inside = cross * cross <= line_limit;
        }
        if (inside)
            out.push_back(point.payload_index);
    };

    const auto x0 = Cell(ax - radius, cell_m_), x1 = Cell(bx + radius, cell_m_);
    // Keep inclusive cell bounds even when interpolation rounds at a grid line.
    const double rounding = 8 * std::numeric_limits<double>::epsilon() * std::max(std::abs(ay), std::abs(by));
    const double y_padding = radius + rounding;
    const double column_cells = 3 + 2 * (radius + y_padding) / cell_m_;
    if (unbounded_cells_ || x0 == -CellLimit || x1 == CellLimit ||
        double(x1 - x0 + 1) * column_cells > 100000) {
        for (const auto &point : all_)
            if (Finite(point.position))
                consider(point);
    } else {
        const double slope = dx > 0 ? dy / dx : 0;
        for (auto x = x0; x <= x1; ++x) {
            // Points in this slab can be close to the segment up to radius away along X.
            const double lo = std::max(ax, double(x) * cell_m_ - radius);
            const double hi = std::min(bx, double(x + 1) * cell_m_ + radius);
            const double y_lo = ay + (lo - ax) * slope, y_hi = ay + (hi - ax) * slope;
            const auto y0 = Cell(std::min(y_lo, y_hi) - y_padding, cell_m_);
            const auto y1 = Cell(std::max(y_lo, y_hi) + y_padding, cell_m_);
            for (auto y = y0; y <= y1; ++y) {
                const auto cell = cells_.find(swapped_axes ? Key(y, x) : Key(x, y));
                if (cell != cells_.end())
                    for (auto i : cell->second)
                        consider(all_[i]);
            }
        }
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
}
template <class Value, class Projection>
void SpatialIndex::QueryRadiusValuesInto(Vec3 p, float radius, std::vector<Value> &out,
                                         Projection project, std::optional<int32_t> excluded_team, bool ordered) const {
    out.clear();
    if (!Finite(p) || !std::isfinite(radius) || radius < 0 || !std::isfinite(cell_m_) ||
        cell_m_ <= 0)
        return;
    auto x0 = Cell(p.x - radius, cell_m_), x1 = Cell(p.x + radius, cell_m_),
         y0 = Cell(p.y - radius, cell_m_), y1 = Cell(p.y + radius, cell_m_);
    auto test = [&](size_t i) {
        const auto &point = all_[i];
        if (excluded_team && point.team == *excluded_team)
            return;
        auto d = point.position - p;
        if (double(d.x) * d.x + double(d.y) * d.y + double(d.z) * d.z <= double(radius) * radius)
            out.push_back(project(point));
    };
    if (double(x1 - x0 + 1) * double(y1 - y0 + 1) > 100000) {
        for (size_t i = 0; i < all_.size(); ++i)
            test(i);
    } else
        for (auto x = x0; x <= x1; ++x)
            for (auto y = y0; y <= y1; ++y) {
                auto i = cells_.find(Key(x, y));
                if (i != cells_.end())
                    for (auto n : i->second)
                        test(n);
            }
    if (ordered) {
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
    }
}
} // namespace battle
