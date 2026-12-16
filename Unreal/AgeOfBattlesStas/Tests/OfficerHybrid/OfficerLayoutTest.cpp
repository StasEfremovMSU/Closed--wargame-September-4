#include "../../Plugins/RegimentBattle/Source/RegimentBattleRuntime/Private/RegimentOfficerLayout.h"
#include <cassert>
#include <limits>

using namespace RegimentOfficerLayout;

int main()
{
    assert(ModeFor(true, false, false) == Mode::Field);
    assert(ModeFor(true, true, false) == Mode::Headquarters);
    assert(ModeFor(false, true, false) == Mode::Hidden);
    assert(ModeFor(true, false, true) == Mode::Hidden);
    assert(Priority(7, 5, 7) < Priority(5, 5, 7));
    assert(Priority(5, 5, 7) < Priority(8, 5, 7));
    // A wide "100%" must remain complete even when the neighbouring caption needs shortening.
    for (double width : {177., 421.})
    {
        const auto row = ArrangeMetric(width, 51.);
        assert(row.valueWidth >= 51.);
        assert(row.valueX + row.valueWidth == width);
        assert(row.captionWidth + 4. <= row.valueX);
    }
    Placement layout;
    Rect first{}, next{};
    assert(layout.Place(400, 290, 180, 44, 800, 82, 440, first));
    assert(first.y + first.h <= 290 - 42);
    assert(layout.Place(401, 292, 180, 44, 800, 82, 440, next));
    assert(!first.Intersects(next));
    assert(!layout.Place(401, -10, 180, 44, 800, 82, 440, next));
    assert(!layout.Place(std::numeric_limits<double>::quiet_NaN(), 200, 180, 44, 800, 82, 440, next));
    assert(!layout.Place(200, 250, 900, 45, 800, 82, 440, next));
    Placement invalid;
    assert(!invalid.Place(100, 110, std::numeric_limits<double>::quiet_NaN(), 23, 800, 82, 440, next));
    assert(!invalid.Place(100, 110, 75, 23, 800, 82, std::numeric_limits<double>::infinity(), next));
    while (layout.Place(400, 295, 180, 44, 800, 82, 440, next)) {}
    assert(layout.Count() < 5);
}
