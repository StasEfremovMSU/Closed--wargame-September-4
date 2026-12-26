#include "battle/FieldPotential.h"

#include "battle/Formation.h"
#include "battle/World.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace battle {
namespace {
using command::KnownContact;
using command::ObservationSource;

constexpr Tick ObservationLifetime = 100;
constexpr float SecondsPerTick = .05f;
constexpr float ContactGap = .55f;

bool IsRear(FieldSector sector) {
    return sector == FieldSector::RearLeft || sector == FieldSector::RearRight;
}

bool IsLeft(FieldSector sector) {
    return sector == FieldSector::LeftFlank || sector == FieldSector::RearLeft;
}

bool Fresh(const World &world, const KnownContact &contact) {
    return contact.regiment && Finite(contact.estimated_pose) && contact.confidence > 0.f &&
           contact.observed_tick <= world.tick && world.tick - contact.observed_tick <= ObservationLifetime &&
           (!contact.estimated_strength || *contact.estimated_strength > 0.f);
}

struct ObservedFormation {
    FormationBlock block;
    bool outward{};
};

ObservedFormation EstimateFormation(const World &world, const KnownContact &contact) {
    if (contact.source == ObservationSource::Direct) {
        const auto *seen = FindRegiment(world, contact.regiment);
        if (seen && seen->pose == contact.estimated_pose && contact.observed_tick == world.tick)
            return {{contact.estimated_pose, Footprint(*seen)}, HasOutwardRanks(seen->formation.shape)};
    }

    // Existing reports carry estimated strength and pose. Use a compact formation
    // estimate until a fresh sighting supplies actual frontage and formation shape.
    const float count = std::clamp(contact.estimated_strength.value_or(12.f), 1.f, 4096.f);
    const auto columns = uint32_t(std::clamp(std::ceil(std::sqrt(count * 1.5f)), 1.f, count));
    const FormationSpec estimated{columns, 1.1f, .25f};
    return {{contact.estimated_pose, Footprint(estimated, uint32_t(std::ceil(count)))}, false};
}

float FacingAngle(float from, float to) {
    return std::abs(std::remainder(to - from, 2.f * Pi));
}

bool FacingFront(Pose target, Vec3 point) {
    auto offset = point - target.position;
    offset.z = 0.f;
    return Dot(Forward(target.yaw), offset) > .57f * Length(offset);
}

std::vector<FormationBlock> FriendlyFieldBlocks(const World &world, const RegimentState &mover) {
    std::vector<FormationBlock> blocks;
    for (const auto &ally : world.regiments)
        if (ally.id != mover.id && ally.team == mover.team && !ally.units.empty() && !FlightSeparates(mover, ally))
            blocks.push_back({ally.pose, Footprint(ally)});
    return blocks;
}

bool EnemyFieldBlock(const World &world, const RegimentState &mover, const KnownContact &contact) {
    return Fresh(world, contact) && contact.allegiance == command::Allegiance::Enemy &&
           (!contact.team || *contact.team != mover.team) &&
           std::abs(contact.estimated_pose.position.z - mover.pose.position.z) <= 4.f;
}

bool IsScreeningRear(const KnownContact &primary, const ObservedFormation &target,
                     const ObservedFormation &screen) {
    const auto delta = screen.block.pose.position - primary.estimated_pose.position;
    const auto &target_size = target.block.footprint;
    const auto &screen_size = screen.block.footprint;
    const float back = -Dot(delta, Forward(primary.estimated_pose.yaw));
    const float side = std::abs(Dot(delta, Right(primary.estimated_pose.yaw)));
    return back > .5f * target_size.depth_m && back < .5f * (target_size.depth_m + screen_size.depth_m) + 10.f &&
           side < .5f * (target_size.width_m + screen_size.width_m) + 1.5f && std::abs(delta.z) < 3.f;
}

bool CanManeuver(const RegimentState &mover, const World &world) {
    return !mover.panic && !mover.units.empty() && mover.speed > 0.f &&
           !mover.flight_capable && !mover.wall_detachment &&
           std::ranges::any_of(mover.units, [&](UnitId id) {
               const auto *unit = FindUnit(world, id);
               return unit && unit->alive && !unit->archer && !IsSiegeEngine(unit->platform) &&
                   unit->platform != BattlePlatform::ScythedChariot;
           });
}

bool OverlapsCommitment(const FieldPotentialQuery &query, Pose approach, FormationFootprint size) {
    return std::ranges::any_of(query.reservations, [&](const FieldCommitment &other) {
        if (other.mover == query.mover || other.width_m <= 0.f)
            return false;
        // The attacking front and the last part of the charge both occupy this lane.
        const auto lane_center = [](Pose end, float depth) {
            end.position = end.position - Forward(end.yaw) * (.5f * depth);
            return end;
        };
        return RectanglesOverlap(lane_center(approach, size.depth_m), {size.width_m + .5f, size.depth_m + 3.f},
                                 lane_center(other.approach, size.depth_m),
                                 {other.width_m + .5f, size.depth_m + 3.f});
    });
}

FieldSector CommittedSector(Pose target, Pose approach) {
    const auto side = Dot(approach.position - target.position, Right(target.yaw));
    const bool rear = Dot(Forward(approach.yaw), Forward(target.yaw)) > .65f;
    if (rear)
        return side < 0.f ? FieldSector::RearLeft : FieldSector::RearRight;
    return side < 0.f ? FieldSector::LeftFlank : FieldSector::RightFlank;
}

float RouteTime(const World &world, const RegimentState &mover, std::span<const Pose> route) {
    float time = 0.f;
    Pose from = mover.pose;
    const auto *first = mover.units.empty() ? nullptr : FindUnit(world, mover.units.front());
    const auto troop = first ? first->troop : UnitTroop::Infantry;
    for (const auto &to : route) {
        const float terrain_speed = TerrainSpeedMultiplier(from.position, to.position, world.scenario.obstacles,
                                                           troop, mover.speed);
        time += Distance(from.position, to.position) / std::max(.2f, mover.speed * terrain_speed);
        // Translation and turning overlap. Add the part of the turn that delays contact.
        time += .35f * FacingAngle(from.yaw, to.yaw) / std::max(.1f, mover.turn_rate);
        from = to;
    }
    return time;
}
} // namespace

bool CanStageObservedFieldSupport(const World &world, const NavigationService &navigation, RegimentId id,
                                  Vec3 goal, std::span<const KnownContact> observations) {
    const auto *mover = FindRegiment(world, id);
    if (!mover)
        return false;
    auto occupied = FriendlyFieldBlocks(world, *mover);
    for (const auto &contact : observations)
        if (EnemyFieldBlock(world, *mover, contact))
            occupied.push_back(EstimateFormation(world, contact).block);
    return FindObservedFlankRoute(navigation, world, *mover, {goal, mover->pose.yaw},
                                  occupied, occupied).status == Status::Ok;
}

bool IsFieldManeuver(FieldSector sector) {
    return IsRear(sector) || sector == FieldSector::LeftFlank || sector == FieldSector::RightFlank;
}

bool FieldApproachStillViable(const World &world, const KnownContact &target, Pose approach,
                              std::span<const KnownContact> observations) {
    if (!Fresh(world, target) || !Finite(approach) || FacingFront(target.estimated_pose, approach.position))
        return false;
    const auto formation = EstimateFormation(world, target);
    if (formation.outward)
        return false;
    auto to_target = target.estimated_pose.position - approach.position;
    const float elevation = std::abs(to_target.z);
    to_target.z = 0.f;
    const float distance = Length(to_target);
    const auto &size = formation.block.footprint;
    const auto frontage_axis = Right(approach.yaw);
    const float frontage = .5f * (std::abs(Dot(Forward(target.estimated_pose.yaw), frontage_axis)) * size.depth_m +
                                  std::abs(Dot(Right(target.estimated_pose.yaw), frontage_axis)) * size.width_m);
    if (elevation >= 3.f || distance > .5f * std::hypot(size.width_m, size.depth_m) + 10.f ||
        Dot(Forward(approach.yaw), to_target) < .5f * distance ||
        std::abs(Dot(frontage_axis, to_target)) > frontage + 2.5f)
        return false;
    if (!IsRear(CommittedSector(target.estimated_pose, approach)))
        return true;
    return std::ranges::none_of(observations, [&](const auto &other) {
        const float age = other.observed_tick <= world.tick ? float(world.tick - other.observed_tick) * SecondsPerTick : 0.f;
        return other.regiment != target.regiment && other.allegiance == command::Allegiance::Enemy &&
            Fresh(world, other) && other.confidence / (1.f + .10f * age) >= .4f &&
            IsScreeningRear(target, formation, EstimateFormation(world, other));
    });
}

FieldPotential EvaluateFieldPotential(const World &world, const NavigationService &navigation,
                                     const FieldPotentialQuery &query) {
    FieldPotential result;
    result.mover = query.mover;
    result.target = query.target;
    const auto *mover = FindRegiment(world, query.mover);
    if (!mover)
        return result;

    for (const auto &contact : query.observations)
        if (Fresh(world, contact))
            result.observations.push_back(contact);
    const auto primary = std::ranges::find(result.observations, result.target, &KnownContact::regiment);
    const bool has_target = primary != result.observations.end() &&
                            primary->allegiance == command::Allegiance::Enemy &&
                            (!primary->team || *primary->team != mover->team);
    const auto *lead = FindRegiment(world, query.front_regiment);
    if (lead && lead->team != mover->team)
        lead = nullptr;
    const Pose enemy = has_target ? primary->estimated_pose : mover->pose;
    const auto forward = Forward(enemy.yaw);
    const auto right = Right(enemy.yaw);
    const auto target = has_target ? EstimateFormation(world, *primary) : ObservedFormation{};
    const auto size = Footprint(*mover);

    auto occupied = FriendlyFieldBlocks(world, *mover);
    auto padded = occupied;
    bool rear_screened = false;
    std::vector<std::pair<FormationBlock, float>> threats;
    for (const auto &contact : result.observations) {
        if (!EnemyFieldBlock(world, *mover, contact))
            continue;
        auto known = EstimateFormation(world, contact);
        occupied.push_back(known.block);
        if (contact.regiment == query.target) {
            known.block.footprint.width_m += 3.6f;
            known.block.footprint.depth_m += 3.6f;
        } else {
            const float age = float(world.tick - contact.observed_tick) * SecondsPerTick;
            const float confidence = std::clamp(contact.confidence, 0.f, 1.f) / (1.f + .10f * age);
            threats.push_back({known.block, confidence});
            rear_screened |= has_target && confidence >= .4f && IsScreeningRear(*primary, target, known);
        }
        padded.push_back(known.block);
    }

    const float target_age = has_target ? float(world.tick - primary->observed_tick) * SecondsPerTick : 0.f;
    const float report_uncertainty = has_target && primary->source != ObservationSource::Direct
        ? .45f + .15f * target_age : 0.f;
    const bool authorized = !query.assignment || (query.assignment->authority.may_pursue &&
        (query.assignment->authority.initiative == command::InitiativePolicy::WithinIntent ||
         query.assignment->authority.initiative == command::InitiativePolicy::Free));
    const bool eligible = has_target && authorized && !query.maneuver_unavailable && CanManeuver(*mover, world) &&
        (!primary->estimated_strength || float(mover->units.size()) >=
            (query.front_pinned ? .15f : .30f) * *primary->estimated_strength);
    const auto within_limit = [&](Vec3 point) {
        return !query.assignment || !query.assignment->authority.pursuit_limit_m ||
            Distance(point, query.assignment->intent.objective_position) <= *query.assignment->authority.pursuit_limit_m;
    };
    const auto contact_point_clear = [&](Pose goal, Vec3 point) {
        const auto edge = goal.position + Forward(goal.yaw) * (.5f * size.depth_m);
        return !EvaluateTerrainShot(edge, point, world.scenario.obstacles).blocked;
    };
    const bool committed_viable = has_target && query.committed && !query.previous_failed &&
                                 FieldApproachStillViable(world, *primary, *query.committed, result.observations);
    const auto committed_sector = committed_viable ? CommittedSector(enemy, *query.committed) : FieldSector::Hold;

    for (FieldSector sector : {FieldSector::Hold, FieldSector::Support, FieldSector::Front, FieldSector::LeftFlank,
                              FieldSector::RightFlank, FieldSector::RearLeft, FieldSector::RearRight}) {
        if (query.only_sector && sector != *query.only_sector)
            continue;
        FieldCandidate candidate;
        candidate.sector = sector;
        candidate.pose = mover->pose;
        candidate.target = query.target;
        const bool maneuver = IsFieldManeuver(sector);
        const bool rear = IsRear(sector);
        const float side = IsLeft(sector) ? -1.f : 1.f;
        const bool committed = sector == committed_sector && maneuver;
        const auto outward = rear ? forward * -1.f : maneuver ? right * side : forward;
        const auto tangent = maneuver && !rear ? forward : right;
        const float extent = .5f * (maneuver && !rear ? target.block.footprint.width_m : target.block.footprint.depth_m);
        const float frontage = .5f * (maneuver && !rear ? target.block.footprint.depth_m : target.block.footprint.width_m);
        const float aim = std::atan2(-outward.y, -outward.x);
        float offset = rear ? side * std::min(frontage * .48f, size.width_m * .36f) : 0.f;
        Vec3 contact = enemy.position + outward * extent + tangent * offset;
        if (sector != FieldSector::Hold && sector != FieldSector::Support) {
            candidate.pose = {contact + outward * (.5f * size.depth_m + ContactGap), aim};
            candidate.pose.position.z = mover->pose.position.z;
        } else if (sector == FieldSector::Support && query.support_goal) {
            candidate.pose = *query.support_goal;
        } else if (sector == FieldSector::Support && lead && lead->id != mover->id) {
            const auto back = Forward(lead->pose.yaw) * -1.f;
            const auto spacing = .5f * (Footprint(*lead).depth_m + size.depth_m) + 2.5f;
            candidate.pose = {lead->pose.position + back * spacing, lead->pose.yaw};
        }
        const auto preferred_offset = Dot(mover->pose.position - enemy.position, tangent) < 0.f ? -1.f : 1.f;
        const auto reject = [&]() -> FieldRejection {
            if (sector == FieldSector::Hold)
                return FieldRejection::None;
            if (sector == FieldSector::Support)
                return query.holds_line ? FieldRejection::HoldsLine : FieldRejection::None;
            if (!has_target)
                return FieldRejection::NoObservation;
            if (!maneuver)
                return query.holds_line ? FieldRejection::HoldsLine : FieldRejection::None;
            if (query.player_axis)
                return FieldRejection::PlayerAxis;
            if (query.holds_line)
                return FieldRejection::HoldsLine;
            if ((!eligible && !committed) || primary->source == ObservationSource::Memory)
                return FieldRejection::Ineligible;
            if (target.outward)
                return FieldRejection::OutwardRanks;
            if (rear && rear_screened)
                return FieldRejection::RearScreened;
            if ((query.committed && !committed) || query.previous_failed)
                return FieldRejection::Commitment;
            return FieldRejection::None;
        };
        candidate.rejection = reject();
        if (committed)
            candidate.pose = *query.committed;

        if (candidate.rejection == FieldRejection::None && sector != FieldSector::Hold) {
            const auto origin = candidate.pose;
            const auto offsets = std::array{0.f, frontage * .48f * preferred_offset,
                                            -frontage * .48f * preferred_offset};
            for (float shift : offsets) {
                if (shift != 0.f && (!maneuver || rear || committed))
                    break;
                candidate.pose = origin;
                candidate.pose.position = candidate.pose.position + tangent * shift;
                if (!within_limit(candidate.pose.position) ||
                    Distance(mover->pose.position, candidate.pose.position) > query.maximum_route_m) {
                    candidate.rejection = FieldRejection::BeyondLimit;
                    continue;
                }
                if (maneuver && OverlapsCommitment(query, candidate.pose, size)) {
                    candidate.rejection = FieldRejection::ReservedWidth;
                    continue;
                }
                if (!FormationTerrainFits(world, candidate.pose, size) ||
                    (sector != FieldSector::Support && !committed &&
                     !contact_point_clear(candidate.pose, contact + tangent * shift))) {
                    candidate.rejection = FieldRejection::Terrain;
                    continue;
                }
                if (committed && (mover->melee_engaged || Distance(mover->pose.position, candidate.pose.position) < 1.f)) {
                    candidate.rejection = FieldRejection::None;
                    break;
                }
                PathResult path;
                if (sector == FieldSector::Support && candidate.pose == mover->pose) {
                    path.status = Status::Ok;
                } else {
                    path = FindObservedFlankRoute(navigation, world, *mover, candidate.pose, occupied, padded);
                }
                if (path.status != Status::Ok) {
                    candidate.rejection = FieldRejection::NoRoute;
                    continue;
                }
                float length = 0.f;
                Vec3 from = mover->pose.position;
                bool inside = true;
                for (const auto &waypoint : path.waypoints) {
                    length += Distance(from, waypoint.position);
                    from = waypoint.position;
                    inside &= within_limit(from);
                }
                if (length > query.maximum_route_m || !inside) {
                    candidate.rejection = FieldRejection::BeyondLimit;
                    continue;
                }
                candidate.rejection = FieldRejection::None;
                candidate.travel_seconds = RouteTime(world, *mover, path.waypoints);
                candidate.route = std::move(path.waypoints);
                break;
            }
        }
        if (candidate.rejection == FieldRejection::None) {
            if (committed) {
                candidate.score = 100.f;
            } else if (sector == FieldSector::Hold) {
                candidate.score = 0.f;
            } else {
                float risk = 0.f;
                for (const auto &[threat, confidence] : threats) {
                    float distance = Distance(candidate.pose.position, threat.pose.position);
                    for (const auto &point : candidate.route)
                        distance = std::min(distance, Distance(point.position, threat.pose.position));
                    risk += confidence * std::max(0.f, 1.5f - .15f * (distance - .5f * threat.footprint.width_m));
                }
                const float cover = lead && query.front_pinned ? (rear ? 1.f : .65f) : 0.f;
                const float exposure = query.front_pinned ? 0.f : rear ? 1.4f : .4f;
                const float gain = rear ? 8.f : maneuver ? 5.f : sector == FieldSector::Front ? 2.2f : 1.1f;
                candidate.score = gain + cover - exposure - risk - report_uncertainty -
                                  .42f * candidate.travel_seconds;
            }
            if (!result.selected || candidate.score > result.candidates[*result.selected].score + .001f)
                result.selected = result.candidates.size();
        }
        result.candidates.push_back(std::move(candidate));
    }
    return result;
}
} // namespace battle
