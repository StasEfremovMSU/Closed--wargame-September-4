#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace RegimentOfficerLayout
{
enum class Mode
{
    Hidden,
    Field,
    Headquarters
};

constexpr Mode ModeFor(bool active, bool sheetOpen, bool specialized)
{
    if (!active || specialized)
        return Mode::Hidden;
    return sheetOpen ? Mode::Headquarters : Mode::Field;
}

constexpr bool OwnGroup(int tier, bool inCommand, bool temporary)
{
    return tier == 2 && inCommand && !temporary;
}

constexpr int Priority(std::uint64_t id, std::uint64_t selected, std::uint64_t crisis)
{
    return id == crisis && crisis ? 0 : id == selected ? 1 : 2;
}

struct MetricRow
{
    double captionWidth, valueX, valueWidth;
};

inline MetricRow ArrangeMetric(double width, double measuredValue)
{
    const double valueWidth = std::ceil(measuredValue) + 1.;
    const double valueX = width - valueWidth;
    return {std::max(0., valueX - 6.), valueX, valueWidth};
}

struct Rect
{
    double x{}, y{}, w{}, h{};

    bool Intersects(const Rect &other) const
    {
        constexpr double gap = 4;
        return x < other.x + other.w + gap && other.x < x + w + gap && y < other.y + other.h + gap && other.y < y + h + gap;
    }
};

class Placement
{
  public:
    bool Place(double x, double y, double w, double h, double width, double top, double bottom, Rect &result)
    {
        if (count == used.size() || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(w) || !std::isfinite(h) ||
            !std::isfinite(width) || !std::isfinite(top) || !std::isfinite(bottom) || x < 0 || x > width || y < top ||
            y > bottom || w <= 0 || h <= 0 || w + 8 > width)
            return false;
        const double left = std::clamp(x - w * .5, 4., width - w - 4.);
        for (const double offset : {-h - 52., -2. * h - 62., -h - 10.})
        {
            const Rect candidate{left, y + offset, w, h};
            if (candidate.y < top || candidate.y + h > bottom)
                continue;
            bool blocked = false;
            for (std::size_t index = 0; index < count; ++index)
                blocked |= candidate.Intersects(used[index]);
            if (!blocked)
            {
                result = used[count++] = candidate;
                return true;
            }
        }
        return false;
    }

    std::size_t Count() const
    {
        return count;
    }
    bool Full() const
    {
        return count == used.size();
    }

  private:
    std::array<Rect, 6> used{};
    std::size_t count{};
};
} // namespace RegimentOfficerLayout
