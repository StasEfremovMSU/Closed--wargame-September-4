#pragma once

#include "battle/Types.h"
#include <functional>
#include <memory>

namespace battle {
struct World;
}

namespace RegimentBattleCrisis {

enum class Kind { Breach, Crossing, Artillery, Flank, Distress };
enum class State { Active, Relieved, Lost, Ended };
enum class FlankSide { Unknown, Left, Right };

struct Result {
    Kind kind{};
    State state{};
    battle::RegimentId regiment{};
    battle::Vec3 position{};
    FlankSide flank{};
    bool actionable{};
};

// The caller can exclude regiments that its mission has yet to reveal or release.
using RegimentVisible = std::function<bool(battle::RegimentId)>;

class Observer {
public:
    Observer();
    ~Observer();

    std::optional<Result> Update(const battle::World &, int32_t team, const RegimentVisible &visible = {});
    void Reset();

private:
    struct History;
    std::unique_ptr<History> history_;
};

} // namespace RegimentBattleCrisis
