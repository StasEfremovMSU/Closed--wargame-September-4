#pragma once

#include "battle/Navigation.h"
#include "battle/command/Messages.h"

namespace battle {
struct World;

enum class FieldSector : uint8_t { Hold, Support, Front, LeftFlank, RightFlank, RearLeft, RearRight };
enum class FieldRejection : uint8_t {
    None, NoObservation, PlayerAxis, HoldsLine, Ineligible, OutwardRanks, RearScreened,
    ReservedWidth, BeyondLimit, Terrain, NoRoute, Commitment, Outscored
};

struct FieldCandidate {
    FieldSector sector{FieldSector::Hold};
    FieldRejection rejection{};
    Pose pose{};
    float score{}, travel_seconds{};
    std::vector<Pose> route;
    RegimentId target{};
};

struct FieldPotential {
    RegimentId mover{}, target{};
    std::vector<command::KnownContact> observations;
    std::vector<FieldCandidate> candidates;
    std::optional<size_t> selected;
};

struct FieldCommitment {
    RegimentId mover{}, target{};
    Pose approach{};
    float width_m{};
};

struct FieldPotentialQuery {
    RegimentId mover{}, target{}, front_regiment{};
    std::span<const command::KnownContact> observations;
    const command::CommandTask *assignment{};
    std::span<const FieldCommitment> reservations;
    std::optional<Pose> committed, support_goal;
    std::optional<FieldSector> only_sector;
    float maximum_route_m{35.f};
    bool front_pinned{}, holds_line{}, player_axis{}, maneuver_unavailable{}, previous_failed{};
};

FieldPotential EvaluateFieldPotential(const World &, const NavigationService &, const FieldPotentialQuery &);
FieldPotential InspectFieldPotential(const World &, const NavigationService &, RegimentId mover);
bool CanStageObservedFieldSupport(const World &, const NavigationService &, RegimentId mover, Vec3 goal,
                                  std::span<const command::KnownContact> observations);
bool IsFieldManeuver(FieldSector);
bool FieldApproachStillViable(const World &, const command::KnownContact &, Pose,
                              std::span<const command::KnownContact> observations = {});
} // namespace battle
