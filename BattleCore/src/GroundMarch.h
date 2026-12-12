#pragma once

namespace battle {
struct World;
struct RegimentState;
struct Pose;

bool CanPassAlliedFormation(const World &, const RegimentState &moving, const RegimentState &other,
                            const Pose *straight_arrival);
} // namespace battle
