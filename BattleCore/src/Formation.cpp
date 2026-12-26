#include "Heroism.h"
#include "battle/Formation.h"
#include "battle/Combat.h"
#include "MagicRules.h"
#include "battle/FortressEquipment.h"
#include "battle/FortressSiege.h"
#include "battle/MarchMission.h"
#include "battle/Control.h"
#include "CavalryTuning.h"
#include "Fortress.h"
#include "LocalMelee.h"
#include "OfficerPresence.h"
#include "OfficerOrderRules.h"
#include "PassageTraffic.h"
#include "RegimentStandardRules.h"
#include "Routing.h"
#include "TerrainSpeed.h"
#include "battle/Officers.h"
#include "battle/OfficerPresence.h"
#include "battle/command/CommandAudit.h"
#include "battle/command/Services.h"
#include <array>
#include <bit>
#ifdef _MSC_VER
#include <execution>
#endif
#include <iterator>
#include <limits>
#include <map>
#include <numeric>
#include <thread>
#include <tuple>
namespace battle {
namespace {
float Angle(float x) {
    return std::remainder(x, 2 * Pi);
}
Vec3 Towards(Vec3 a, Vec3 b, float distance) {
    auto d = b - a;
    float n = Length(d);
    return n <= distance ? b : a + d * (distance / n);
}
float OrderedPaceMultiplier(MovementPace pace) {
    switch (pace) {
    case MovementPace::March: return 1.15f;
    case MovementPace::Run: return 1.45f;
    default: return 1.f;
    }
}
float PaceMultiplier(const World &world, const RegimentState &regiment) {
    if (regiment.panic)
        return 1.f;
    if (regiment.ai_action == OrderType::FallBack)
        return .5f; // An organized retreat preserves the front at half movement.
    const float follow_scale = HasOfficerOrder(world, regiment, OfficerOrderAction::FollowMe) &&
        regiment.following_officer == regiment.officer_order.issuer ? 1.25f : 1.f;
    constexpr float ChargePace = 1.45f;
    if (regiment.pursuit_target)
        return ChargePace;
    if (regiment.cavalry_phase == CavalryPhase::Approach && !regiment.units.empty()) {
        const auto &lead = *FindUnit(world, regiment.units.front());
        if (lead.platform == BattlePlatform::ScythedChariot) {
            const float runup = std::min(1.f, regiment.charge_runup_m / ChariotChargeRunupM);
            return std::lerp(ChariotChargeStartPace, ChargePace, runup);
        }
        const auto tuning = HorseCavalryTuning(lead);
        const float runup = std::min(1.f, regiment.charge_runup_m / tuning.charge_runup_m);
        return std::lerp(tuning.charge_start_pace, ChargePace, runup);
    }
    if (!regiment.order || regiment.order->status != OrderStatus::Active)
        return follow_scale;
    return follow_scale * OrderedPaceMultiplier(regiment.order->pace);
}
float RankRefillSpeed(const UnitState &unit, float pace, float fatigue_factor, bool disordered,
                      float pressure_factor) {
    const float dragon_speed = unit.pose.position.z > 0.f
        ? DragonFlightSpeedScale(unit) : DragonGroundSpeedScale(unit);
    const float paced_speed = unit.speed * pace * dragon_speed;
    return (IsSiegeEngine(unit.platform) ? std::min(SiegeTravelLimit(unit.platform, unit.field_gun_class), paced_speed)
                                        : paced_speed) *
           fatigue_factor * (disordered ? .82f : 1.f) * pressure_factor;
}

float WheelGroundFactor(const World &world, const RegimentState &regiment, float turn, float dt,
                        float fatigue_factor, bool disordered, float pressure_factor, float march_scale) {
    if (turn == 0.f || (!world.scenario.hill && world.scenario.obstacles.empty()))
        return 1.f;
    const auto axis = Forward(turn);
    const float pace = PaceMultiplier(world, regiment) * march_scale;
    float factor = 1.f;
    for (const auto id : regiment.units) {
        const auto &unit = *FindUnit(world, id);
        if (unit.control == ControlMode::PlayerControlled || unit.skirmisher ||
            unit.skirmisher_returning || unit.slot_index >= regiment.slots.size())
            continue;
        const auto start = regiment.slots[unit.slot_index].position;
        const auto offset = start - regiment.pose.position;
        const auto end = regiment.pose.position + Vec3{
            offset.x * axis.x - offset.y * axis.y, offset.x * axis.y + offset.y * axis.x, offset.z};
        const float travel = Distance(start, end);
        if (travel < .00001f)
            continue;
        const float speed = RankRefillSpeed(unit, pace, fatigue_factor, disordered, pressure_factor);
        const float hill = world.scenario.hill
            ? HillUphillSpeedMultiplier(*world.scenario.hill, start, end, unit.troop, speed) : 1.f;
        // A locally blocked rider still obeys its own terrain check. Do not stop
        // the legal wheel of the entire formation because one rider cannot follow.
        if (hill == 0.f)
            continue;
        const float terrain = TerrainSpeedMultiplier(start, end, world.scenario.obstacles, unit.troop, speed);
        // Do not spend more of this turn than the slowest file can cover on its terrain.
        factor = std::min(factor, speed * dt * hill * terrain / travel);
        if (factor <= 0.f)
            return 0.f;
    }
    return factor;
}

bool CanShareTranslation(const World &world, const RegimentState &regiment) {
    return !regiment.units.empty() && !regiment.panic && !regiment.melee_engaged &&
           !regiment.following_officer && !IsDeploying(world, regiment);
}

uint32_t WedgeRanks(uint32_t count) {
    uint32_t ranks = 0;
    for (; count > ranks; ++ranks)
        count -= ranks;
    return ranks;
}

struct PerimeterLayout {
    uint32_t first_ring_steps;
    uint32_t points_per_step;
};

PerimeterLayout Perimeters(uint32_t count, FormationShape shape) {
    const uint32_t rings = std::clamp(uint32_t(std::sqrt(float(count))) / 4u, 1u, 4u);
    if (shape == FormationShape::Square) {
        // Choose enough edge positions for the intended number of ranks, leaving the center open.
        const uint32_t per_ring = 4 * rings;
        return {(count - 1) / per_ring + rings, 4};
    }
    const uint32_t per_ring = 6 * rings;
    return {std::max(rings, uint32_t((uint64_t(count) + 3 * rings * (rings - 1) - 1) /
                                   per_ring + 1)), 6};
}

float TestudoSpacing(const FormationSpec &formation) {
    return std::min(formation.spacing_m,
                    std::max(.60f * formation.spacing_m, 2.f * formation.body_radius_m + .04f));
}

float GridSpacing(const FormationSpec &formation) {
    switch (formation.shape) {
    case FormationShape::Testudo: return TestudoSpacing(formation);
    case FormationShape::OpenOrder:
    case FormationShape::Avalanche: return OpenOrderSlotSpacing(formation);
    default: return formation.spacing_m;
    }
}

void SetOutwardSlots(std::vector<Pose> &slots, const FormationSpec &formation, Pose centre,
                     uint32_t count) {
    if (count == 1) {
        slots[0] = centre;
        return;
    }
    const auto forward = Forward(centre.yaw);
    const auto right = Right(centre.yaw);
    const auto layout = Perimeters(count, formation.shape);
    const bool square = formation.shape == FormationShape::Square;
    uint32_t index = 0;
    for (auto steps = layout.first_ring_steps; index < count && steps > 0; --steps) {
        const auto ring_size = uint32_t(std::min<uint64_t>(count - index,
                                                        uint64_t(steps) * layout.points_per_step));
        const float extent = float(steps) * formation.spacing_m * (square ? .5f : 1.f);
        for (uint32_t i = 0; i < ring_size; ++i) {
            if (square) {
                const float progress = 4.f * float(i) / float(ring_size);
                const uint32_t side = std::min(3u, uint32_t(progress));
                const float along = extent * (2.f * (progress - float(side)) - 1.f);
                const float yaw = centre.yaw + Pi * .5f * float(side);
                slots[index++] = {centre.position + Forward(yaw) * extent + Right(yaw) * along, yaw};
            } else {
                const float angle = 2.f * Pi * float(i) / float(ring_size);
                slots[index++] = {centre.position + forward * (extent * std::cos(angle)) +
                                                   right * (extent * std::sin(angle)), centre.yaw + angle};
            }
        }
    }
}

uint32_t FormationSlotPattern(uint32_t index) {
    // An integer mix keeps offsets attached to slots as the regiment translates and rotates.
    uint32_t value = index + 0x9e3779b9u;
    value = (value ^ (value >> 16)) * 0x7feb352du;
    value = (value ^ (value >> 15)) * 0x846ca68bu;
    return value ^ (value >> 16);
}

void SetFormationSlots(std::vector<Pose> &slots, const FormationSpec &formation, Pose centre,
                       uint32_t count, bool routing = false) {
    if (!formation.columns || !count) {
        slots.clear();
        return;
    }
    slots.resize(count);
    if (HasOutwardRanks(formation.shape)) {
        SetOutwardSlots(slots, formation, centre, count);
        return;
    }
    const auto forward = Forward(centre.yaw);
    const auto right = Right(centre.yaw);
    if (formation.shape == FormationShape::Wedge) {
        const uint32_t rows = WedgeRanks(count);
        for (uint32_t rank = 0, index = 0; rank < rows; ++rank) {
            const uint32_t files = std::min(rank + 1, count - index);
            const float x = (float(rows - 1) * .5f - float(rank)) * formation.spacing_m;
            for (uint32_t file = 0; file < files; ++file) {
                const float y = (float(file) - float(files - 1) * .5f) * formation.spacing_m;
                slots[index++] = {centre.position + forward * x + right * y, centre.yaw};
            }
        }
        return;
    }
    const uint32_t rows = (count - 1) / formation.columns + 1;
    const float spacing = GridSpacing(formation);
    const float rank_offset = HasStaggeredRanks(formation.shape) && rows > 1 ? .25f * spacing : 0.f;
    const float free_gap = std::max(0.f, spacing - 2.f * formation.body_radius_m);
    const float rout_gap = routing ? free_gap * .42f : 0.f;
    const float stagger = formation.shape == FormationShape::Rectangle && !routing
        ? free_gap * .4f * formation.slot_stagger : 0.f;
    const float half_depth = float(rows - 1) * .5f * spacing;
    const float half_width = float(formation.columns - 1) * .5f * spacing + rank_offset;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t rank = i / formation.columns;
        float x = (float(rows - 1) * .5f - float(rank)) * spacing;
        float y = (float(i % formation.columns) - float(formation.columns - 1) * .5f) * spacing +
                  (rank % 2 ? rank_offset : -rank_offset);
        if (rout_gap > 0.f) {
            // Break the standing alignment within the existing swept footprint and body clearance.
            x = std::clamp(x + ((i + rank) % 2 ? rout_gap : -rout_gap), -half_depth, half_depth);
            y = std::clamp(y + (float((i + rank) % 3) - 1.f) * rout_gap, -half_width, half_width);
        } else if (formation.shape == FormationShape::Avalanche && rows > 1) {
            // Orcs keep staggered files but no longer advance shoulder to shoulder.
            const auto pattern = FormationSlotPattern(i);
            const float stride = free_gap * (.07f + float(pattern & 255u) * (.12f / 255.f) +
                                              (i % formation.columns % 2 ? .17f : 0.f));
            x += rank == rows - 1 ? stride : rank == 0 ? -stride : ((pattern & 256u) ? stride : -stride);
        } else if (stagger > 0.f) {
            const uint32_t pattern = FormationSlotPattern(i);
            const float ahead = float(pattern & 255u) * (2.f / 255.f) - 1.f;
            const float aside = float((pattern >> 8) & 255u) * (2.f / 255.f) - 1.f;
            x = std::clamp(x + ahead * stagger, -half_depth, half_depth);
            // Leave extra space between files so mixed-rank troops can exchange positions.
            y = std::clamp(y + aside * stagger * .45f, -half_width, half_width);
        }
        slots[i] = {centre.position + forward * x + right * y, centre.yaw};
    }
}

bool HasNegativeZero(Vec3 position) {
    return (position.x == 0.f && std::signbit(position.x)) ||
           (position.y == 0.f && std::signbit(position.y)) ||
           (position.z == 0.f && std::signbit(position.z));
}

bool IsArtilleryBattery(const World &world, const RegimentState &regiment) {
    return std::ranges::any_of(regiment.units, [&](UnitId id) {
        const auto *unit = FindUnit(world, id);
        return unit && IsSiegeEngine(unit->platform);
    });
}
} // namespace
void OpenSkirmishSpacing(FormationSpec &formation) {
    formation.spacing_m = std::max({formation.spacing_m, 1.8f, 4.f * formation.body_radius_m});
}
float OpenOrderSlotSpacing(const FormationSpec &formation) {
    return std::max({1.8f, 1.5f * formation.spacing_m, 5.f * formation.body_radius_m});
}
std::vector<Pose> BuildFormationSlots(const FormationSpec &formation, Pose centre, uint32_t count) {
    std::vector<Pose> slots;
    SetFormationSlots(slots, formation, centre, count);
    return slots;
}

static bool FaceMagicRingSlots(const World &w, RegimentState &regiment) {
    if (MagicCircleRegimentSchool(w, regiment) == MagicSchool::None)
        return false;
    for (auto &slot : regiment.slots)
        FaceMagicCircleCenter(slot, regiment.pose.position);
    return true;
}
FormationFootprint Footprint(const FormationSpec &formation, uint32_t count) {
    if (!count || !formation.columns)
        return {};
    const float body_width = 2 * formation.body_radius_m;
    if (HasOutwardRanks(formation.shape)) {
        const auto layout = Perimeters(count, formation.shape);
        const float side = count == 1 ? 0.f : float(layout.first_ring_steps) * formation.spacing_m *
            (formation.shape == FormationShape::Square ? 1.f : 2.f);
        return {side + body_width, side + body_width};
    }
    if (formation.shape == FormationShape::Wedge) {
        const uint32_t rows = WedgeRanks(count);
        const uint32_t last = count - uint32_t(uint64_t(rows) * (rows - 1) / 2);
        const uint32_t width = std::max(rows - 1, last);
        return {float(width - 1) * formation.spacing_m + body_width,
                float(rows - 1) * formation.spacing_m + body_width};
    }
    const uint32_t rows = (count - 1) / formation.columns + 1;
    const float spacing = GridSpacing(formation);
    const float extra_width = HasStaggeredRanks(formation.shape) && rows > 1 ? .5f * spacing : 0.f;
    return {(formation.columns - 1) * spacing + extra_width + body_width,
            float(rows - 1) * spacing + body_width};
}

namespace {
bool HasRectangularFiles(const RegimentState &r) {
    return r.formation.shape == FormationShape::Rectangle && !r.wall_detachment &&
           !r.fortress_transit && !r.flight_capable && !r.loose_skirmish && !r.autonomous_single_figure;
}

bool HasCommandFiles(const RegimentState &r) {
    return r.following_officer && r.follow_position != RegimentFollowPosition::BehindOfficer &&
           !r.panic && HasRectangularFiles(r);
}

struct CommandGrid {
    FormationSpec formation;
    uint32_t count{}, width{}, middle{};
};

CommandGrid RankGrid(const RegimentState &r, UnitId officer) {
    const auto members = r.slots.empty() ? r.units.size() : r.slots.size();
    const bool guest = officer && std::ranges::find(r.units, officer) == r.units.end();
    const auto count = uint32_t(members + unsigned(guest));
    auto formation = r.formation;
    formation.slot_stagger = 0.f;
    const auto width = std::min(count, std::max(3u, formation.columns));
    return {formation, count, width, width ? (width - 1) / 2 : 0};
}
} // namespace

Pose RankCommandPost(const RegimentState &r, RegimentFollowPosition position) {
    const bool rear = position == RegimentFollowPosition::RearRank;
    if (!HasRectangularFiles(r)) {
        const float reach = Footprint(r).depth_m * .5f + std::max(.25f, r.formation.body_radius_m) + .30f;
        return {r.pose.position + Forward(r.pose.yaw) * (rear ? -reach : reach), r.pose.yaw};
    }
    const auto grid = RankGrid(r, r.following_officer);
    const auto footprint = Footprint(grid.formation, grid.count);
    const float depth = footprint.depth_m * .5f - grid.formation.body_radius_m;
    const float file = (float(grid.middle) - .5f * (float(grid.width) - 1.f)) * grid.formation.spacing_m;
    return {r.pose.position + Forward(r.pose.yaw) * (rear ? -depth : depth) + Right(r.pose.yaw) * file, r.pose.yaw};
}

FormationFootprint Footprint(const RegimentState &r) {
    if (HasCommandFiles(r)) {
        const auto grid = RankGrid(r, r.following_officer);
        auto size = Footprint(grid.formation, grid.count);
        size.width_m = std::max(size.width_m, float(grid.width - 1) * grid.formation.spacing_m + 2.f * grid.formation.body_radius_m);
        return size;
    }
    return Footprint(r.formation, uint32_t(r.slots.empty() ? r.units.size() : r.slots.size()));
}

bool IsFormationFrontRank(const RegimentState &regiment, const UnitState &unit) {
    if (HasRectangularFiles(regiment) && unit.slot_index < regiment.slots.size()) {
        const auto depth = Dot(regiment.slots[unit.slot_index].position - regiment.pose.position, Forward(regiment.pose.yaw));
        const auto front = Footprint(regiment.formation, uint32_t(regiment.slots.size())).depth_m * .5f -
                           regiment.formation.body_radius_m;
        // A visiting officer can add half a rank spacing to the front edge.
        return depth > front - .49f * regiment.formation.spacing_m;
    }
    if (HasOutwardRanks(regiment.formation.shape)) {
        const auto count = uint32_t(regiment.slots.size());
        if (unit.slot_index >= count)
            return false;
        const auto perimeter = Perimeters(count, regiment.formation.shape);
        return unit.slot_index < uint64_t(perimeter.first_ring_steps) * perimeter.points_per_step;
    }
    if (regiment.formation.shape != FormationShape::Wedge)
        return unit.slot_index < regiment.formation.columns;
    const auto count = uint32_t(regiment.slots.size());
    if (unit.slot_index >= count)
        return false;
    uint32_t first = 0;
    uint32_t width = 1;
    for (; first + width <= unit.slot_index; ++width)
        first += width;
    // Both sloping edges have open ground ahead. The interior files follow behind them.
    return unit.slot_index == first || unit.slot_index == first + std::min(width, count - first) - 1;
}

bool IsAtFormationPost(const RegimentState &regiment, const UnitState &unit) {
    const Vec3 offset = unit.pose.position - unit.slot.position;
    const float tolerance = std::max(.18f, regiment.formation.spacing_m * .38f);
    return unit.alive && unit.control == ControlMode::FormationControlled && !unit.skirmisher &&
           !unit.skirmisher_returning && unit.slot_index < regiment.slots.size() &&
           offset.x * offset.x + offset.y * offset.y <= tolerance * tolerance;
}

bool CanUseFormationShape(FormationShape shape, const UnitSpec &unit) {
    return shape == FormationShape::Rectangle || (unit.platform == BattlePlatform::None &&
        (shape == FormationShape::Wedge ? unit.troop == UnitTroop::Mounted
         : unit.troop != UnitTroop::Mounted || (shape == FormationShape::OpenOrder && unit.cavalry == CavalryClass::Light)));
}
bool UsesMountedBowSkirmish(const World &world, const RegimentState &regiment) {
    if (regiment.units.empty() || FindUnit(world, regiment.units.front())->cavalry != CavalryClass::Light)
        return false;
    return std::ranges::count_if(regiment.units, [&](UnitId id) {
        const auto &unit = *FindUnit(world, id);
        return IsMountedArchery(unit) && unit.ammunition_remaining;
    }) > std::ssize(regiment.units) / 2;
}
bool UsesLinearInfantry(const World &w, const RegimentState &r) {
    return w.scenario.rules.regiment_tactics && w.scenario.rules.linear_infantry &&
           !r.units.empty() && std::ranges::all_of(r.units, [&](UnitId id) {
               const auto &unit = *FindUnit(w, id);
               return unit.troop != UnitTroop::Mounted && unit.platform == BattlePlatform::None;
           });
}
FormationSpec LinearInfantryFormation(FormationSpec spec, uint32_t count, bool firing_line) {
    // A large formation represents several ranks of a battalion rather than a map-wide line.
    const uint32_t line = std::min(64u, count / 2 + count % 2);
    const uint32_t column = std::min(24u, count / 4);
    spec.columns = std::max(1u, firing_line ? line : column);
    spec.shape = FormationShape::Rectangle;
    spec.slot_stagger = 0.f;
    return spec;
}
FormationSpec LinearInfantryFormation(const RegimentState &r, bool firing_line) {
    return LinearInfantryFormation(r.formation, uint32_t(r.units.size()), firing_line);
}
bool IsLinearFiringLine(const RegimentState &r) {
    const auto layout_size = uint32_t(r.slots.empty() ? r.units.size() : r.slots.size());
    return r.formation.shape == FormationShape::Rectangle &&
           r.formation.columns >= LinearInfantryFormation(r.formation, layout_size, true).columns;
}
namespace {
bool RankParticipant(const UnitState &unit) {
    return unit.alive && unit.control == ControlMode::FormationControlled &&
           !unit.skirmisher && !unit.skirmisher_returning;
}

bool RangedRankMember(const UnitState &unit) {
    return unit.archer && (!unit.ammunition || unit.ammunition_remaining);
}

bool MeleeRankMember(const World &world, const UnitState &unit) {
    return !unit.archer && std::ranges::find(world.officers, unit.id, &OfficerSpec::unit) ==
                           world.officers.end();
}

void PrioritizeRanks(const World &w, const RegimentState &r,
                     std::vector<UnitState *> &rank_order) {
    if (r.rank_layout != RankPriority::Automatic && r.formation.shape == FormationShape::Rectangle) {
        std::stable_partition(rank_order.begin(), rank_order.end(), [&](const auto *unit) {
            return RankParticipant(*unit) && (r.rank_layout == RankPriority::RangedFront
                                              ? RangedRankMember(*unit) : MeleeRankMember(w, *unit));
        });
        return;
    }
    if (!IsDeploying(w, r) && UsesLinearInfantry(w, r) && IsLinearFiringLine(r))
        std::stable_partition(rank_order.begin(), rank_order.end(), [](const auto *unit) {
            return unit->ranged_weapon == RangedWeapon::Musket &&
                   (!unit->ammunition || unit->ammunition_remaining) &&
                   !unit->skirmisher && !unit->skirmisher_returning &&
                   unit->control != ControlMode::PlayerControlled;
        });
}

std::vector<UnitState *> RankMembers(World &w, const RegimentState &r) {
    std::vector<UnitState *> members;
    members.reserve(r.units.size());
    for (const auto id : r.units)
        members.push_back(FindUnit(w, id));
    return members;
}

Vec3 RankPosition(const UnitState &unit) {
    return unit.control == ControlMode::PlayerControlled || unit.skirmisher || unit.skirmisher_returning
        ? unit.slot.position : unit.pose.position;
}

void CenterCommandRanks(const World &w, const RegimentState &r, std::vector<UnitState *> &ranks) {
    if (!r.center_command_ranks || HasOutwardRanks(r.formation.shape) ||
        r.formation.shape == FormationShape::Wedge || ranks.empty())
        return;
    const auto columns = std::min<size_t>(r.formation.columns, ranks.size());
    const auto center_file = (columns - 1) / 2;
    auto rear = ((ranks.size() - 1) / columns) * columns;
    if (rear && rear + center_file >= ranks.size())
        rear -= columns;
    const auto mid_rear = rear + center_file;
    const auto officer = [&](const UnitState *unit) -> uint32_t {
        const auto record = std::ranges::find(w.officers, unit->id, &OfficerSpec::unit);
        return record == w.officers.end() ? 0 : record->role;
    };
    const auto place = [&](uint32_t role, size_t rank) {
        const auto source = std::ranges::find_if(ranks, [&](const auto *unit) { return officer(unit) == role; });
        if (source != ranks.end())
            std::iter_swap(source, ranks.begin() + rank);
    };
    if (rear) {
        place(3, mid_rear);
        if (center_file + 1 < columns && mid_rear + 1 < ranks.size())
            place(4, mid_rear + 1);
    }
    place(2, center_file);
}

void MatchNearestSlots(std::span<const Pose> slots, std::vector<UnitState *> &members) {
    for (size_t i = 0; i < slots.size(); ++i) {
        auto best = members.begin() + i;
        float best_distance = std::numeric_limits<float>::infinity();
        for (auto candidate = best; candidate != members.end(); ++candidate) {
            const Vec3 delta = RankPosition(**candidate) - slots[i].position;
            const float distance = Dot(delta, delta);
            if (distance < best_distance) {
                best_distance = distance;
                best = candidate;
            }
        }
        std::iter_swap(members.begin() + i, best);
    }
}

void PreferShorterReformPaths(const RegimentState &r, std::vector<UnitState *> &rank_order) {
    const auto columns = std::min<size_t>(r.formation.columns, rank_order.size());
    const auto forward = Forward(r.pose.yaw);
    const auto right = Right(r.pose.yaw);
    auto file_order = rank_order;
    std::ranges::stable_sort(file_order, {}, [&](const auto *unit) {
        return Dot(RankPosition(*unit), right);
    });
    // Narrowing can divide an old rank among many new ranks. Assigning by file
    // first keeps the two wings on their own sides when that shortens the paths.
    float rank_travel = 0.f, file_travel = 0.f;
    size_t first = 0;
    for (size_t file = 0; file < columns; ++file) {
        const auto count = (rank_order.size() - file - 1) / columns + 1;
        std::stable_sort(file_order.begin() + first, file_order.begin() + first + count,
            [&](const auto *a, const auto *b) {
                return Dot(RankPosition(*a), forward) > Dot(RankPosition(*b), forward);
            });
        for (size_t rank = 0; rank < count; ++rank) {
            const auto post = r.slots[rank * columns + file].position;
            const auto by_rank = RankPosition(*rank_order[rank * columns + file]) - post;
            const auto by_file = RankPosition(*file_order[first + rank]) - post;
            rank_travel += Dot(by_rank, by_rank);
            file_travel += Dot(by_file, by_file);
        }
        first += count;
    }
    if (file_travel < rank_travel) {
        first = 0;
        for (size_t file = 0; file < columns; ++file)
            for (size_t post = file; post < rank_order.size(); post += columns)
                rank_order[post] = file_order[first++];
    }
}

void SortPhysicalRanks(Pose pose, size_t columns, std::vector<UnitState *> &rank_order) {
    const auto forward = Forward(pose.yaw);
    const auto right = Right(pose.yaw);
    std::stable_sort(rank_order.begin(), rank_order.end(), [&](const auto *a, const auto *b) {
        return Dot(RankPosition(*a), forward) > Dot(RankPosition(*b), forward);
    });
    for (size_t i = 0; i < rank_order.size(); i += columns) {
        const auto last = std::min(rank_order.size(), i + columns);
        std::stable_sort(rank_order.begin() + i, rank_order.begin() + last, [&](const auto *a, const auto *b) {
            return Dot(RankPosition(*a), right) < Dot(RankPosition(*b), right);
        });
    }
}

void ReformMountedMarchRanks(World &world, RegimentState &regiment) {
    if (regiment.formation.shape != FormationShape::Rectangle ||
        regiment.rank_layout != RankPriority::Automatic || regiment.center_command_ranks ||
        regiment.units.size() != regiment.slots.size() || !UsesAlliedGroundPassage(world, regiment))
        return;
    auto riders = RankMembers(world, regiment);
    bool displaced = false;
    for (const auto *rider : riders) {
        if (!rider || !rider->alive || !IsHorseCavalry(*rider) || rider->dragon_body_wound_limit ||
            rider->time_skiff || rider->control != ControlMode::FormationControlled ||
            rider->skirmisher || rider->skirmisher_returning || rider->slot_index >= regiment.slots.size() ||
            IsTimeSuspended(world, regiment.id, rider->id))
            return;
        const auto offset = rider->pose.position - regiment.slots[rider->slot_index].position;
        const float regroup = 2.f * regiment.formation.spacing_m;
        displaced |= Dot(offset, offset) > regroup * regroup;
    }
    if (!displaced)
        return;
    // Files that passed opposite ends of an allied line can arrive out of order.
    // Fill posts in physical order so the rear ranks do not trap riders assigned to the front.
    SortPhysicalRanks(regiment.pose, regiment.formation.columns, riders);
    PreferShorterReformPaths(regiment, riders);
    for (size_t i = 0; i < riders.size(); ++i)
        riders[i]->slot_index = uint32_t(i);
}
} // namespace
bool SupportsRankPriority(const World &w, const RegimentState &r) {
    if (!w.scenario.rules.regiment_tactics || !w.scenario.rules.mixed_rank_tactics ||
        r.formation.shape != FormationShape::Rectangle || r.loose_skirmish || r.units.size() < 2)
        return false;
    bool ranged = false, melee = false;
    for (const auto id : r.units) {
        const auto &unit = *FindUnit(w, id);
        if (unit.troop == UnitTroop::Mounted || unit.platform != BattlePlatform::None)
            return false;
        if (!RankParticipant(unit))
            continue;
        ranged |= RangedRankMember(unit);
        if (!melee)
            melee = MeleeRankMember(w, unit);
    }
    return ranged && melee;
}

void UpdateRegimentRankLayout(World &w, RegimentState &r, RankPriority automatic) {
    const auto desired = r.rank_priority == RankPriority::Automatic ? automatic : r.rank_priority;
    if (desired == r.rank_layout || r.panic || r.disordered || r.melee_engaged || IsDeploying(w, r) ||
        !SupportsRankPriority(w, r))
        return;
    r.rank_layout = desired;
    ReformRegiment(w, r.id, r.formation);
}

Status SetRegimentRankPriority(World &w, RegimentId id, RankPriority priority) {
    auto *r = FindRegiment(w, id);
    if (!r)
        return Status::NotFound;
    if (r->wall_detachment || priority > RankPriority::MeleeFront ||
        (priority != RankPriority::Automatic && !SupportsRankPriority(w, *r)))
        return Status::InvalidInput;
    r->rank_priority = priority;
    UpdateRegimentRankLayout(w, *r, r->rank_layout);
    r->decision_tick = 0;
    return Status::Ok;
}

bool RectanglesOverlap(Pose a, FormationFootprint af, Pose b, FormationFootprint bf) {
    if (af.width_m <= 0 || af.depth_m <= 0 || bf.width_m <= 0 || bf.depth_m <= 0)
        return false;
    auto ax = Forward(a.yaw), ay = Right(a.yaw), bx = Forward(b.yaw), by = Right(b.yaw);
    for (auto axis : {ax, ay, bx, by}) {
        float ra =
            std::abs(Dot(axis, ax)) * af.depth_m * .5f + std::abs(Dot(axis, ay)) * af.width_m * .5f;
        float rb =
            std::abs(Dot(axis, bx)) * bf.depth_m * .5f + std::abs(Dot(axis, by)) * bf.width_m * .5f;
        if (std::abs(Dot(b.position - a.position, axis)) >= ra + rb - 0.00001f)
            return false;
    }
    return true;
}
float SweepLimit(Pose a, Pose end, FormationFootprint af, Pose b, FormationFootprint bf) {
    if (af.width_m <= 0 || af.depth_m <= 0 || bf.width_m <= 0 || bf.depth_m <= 0)
        return 1;
    auto ax = Forward(a.yaw), ay = Right(a.yaw), bx = Forward(b.yaw), by = Right(b.yaw);
    const float turn = std::abs(Angle(end.yaw - a.yaw));
    const bool rotating = turn > .00001f;
    const auto ex = rotating ? Forward(end.yaw) : ax;
    const auto ey = rotating ? Right(end.yaw) : ay;
    const float radius_cap = rotating ? std::hypot(af.width_m, af.depth_m) * .5f : 0.f;
    const float inverse_cosine = rotating ? 1.f / std::max(.001f, std::cos(.5f * turn)) : 1.f;
    const std::array axes{ax, ay, bx, by, ex, ey};
    const auto projected = [&](Vec3 axis, Vec3 forward, Vec3 right) {
        return .5f * (std::abs(Dot(axis, forward)) * af.depth_m + std::abs(Dot(axis, right)) * af.width_m);
    };
    float enter = -1e30f, leave = 1e30f;
    for (const auto axis : std::span(axes).first(rotating ? 6 : 4)) {
        float ra = std::abs(Dot(axis, ax)) * af.depth_m * .5f + std::abs(Dot(axis, ay)) * af.width_m * .5f;
        // If a corner reaches its maximum projection between the endpoints, the closer endpoint
        // lies within half the turn of that maximum. This bounds the swept rectangle on each axis.
        if (rotating)
            ra = std::min(radius_cap, std::max(ra, projected(axis, ex, ey)) * inverse_cosine);
        float rb =
            std::abs(Dot(axis, bx)) * bf.depth_m * .5f + std::abs(Dot(axis, by)) * bf.width_m * .5f;
        float radius = ra + rb;
        float d = Dot(b.position - a.position, axis), v = Dot(end.position - a.position, axis);
        if (std::abs(v) < 1e-9f) {
            if (std::abs(d) >= radius - .00001f)
                return 1;
            continue;
        }
        float x = (d - radius) / v, y = (d + radius) / v;
        if (x > y)
            std::swap(x, y);
        enter = std::max(enter, x);
        leave = std::min(leave, y);
        if (enter >= leave)
            return 1;
    }
    if (leave <= .00001f || enter >= 1)
        return 1;
    return std::clamp(enter - .00001f, 0.f, 1.f);
}
namespace {
std::vector<const RegimentState *> TranslationMembers(const World &w, std::span<const RegimentId> members) {
    if (members.size() < 2)
        return {};
    const auto *first = FindRegiment(w, members.front());
    if (!first)
        return {};
    std::vector<const RegimentState *> moving;
    for (auto id : members) {
        const auto *regiment = FindRegiment(w, id);
        if (!regiment || regiment->team != first->team || !CanShareTranslation(w, *regiment) ||
            std::ranges::find(moving, regiment) != moving.end())
            return {};
        moving.push_back(regiment);
    }
    return moving;
}
bool GroupSegmentClear(const World &w, const std::vector<const RegimentState *> &moving,
                       Vec3 offset, Vec3 delta) {
    for (const auto *regiment : moving) {
        const Pose start{regiment->pose.position + offset, regiment->pose.yaw};
        const Pose end{start.position + delta, start.yaw};
        const auto size = Footprint(*regiment);
        if (w.scenario.hill && !(regiment->flight_capable && start.position.z >= 5.f) &&
            !HillSegmentPassable(*w.scenario.hill, start.position, end.position,
                FindUnit(w, regiment->units.front())->troop))
            return false;
        if (const auto &bounds = w.scenario.field_bounds) {
            const auto inset = TerrainFieldInset(*bounds, start.yaw, size.depth_m * .5f,
                                                 size.width_m * .5f);
            if (std::abs(end.position.x) > inset.x || std::abs(end.position.y) > inset.y)
                return false;
        }
        for (const auto &other : w.regiments) {
            if (other.id == regiment->id || other.units.empty() || FlightSeparates(*regiment, other) ||
                VacatesMarchLane(w, *regiment, end, other))
                continue;
            const auto footprint = Footprint(other);
            if (std::ranges::find(moving, &other) != moving.end()) {
                if (RectanglesOverlap(regiment->pose, size, other.pose, footprint))
                    return false;
            } else if (SweepLimit(start, end, size, other.pose, footprint) < .99999f ||
                       RectanglesOverlap(end, size, other.pose, footprint))
                return false;
        }
        for (const auto &area : w.scenario.obstacles) {
            if (regiment->flight_capable && FlightClearsTerrain(start.position.z, area, w))
                continue;
            const Pose obstacle{{(area.min_x + area.max_x) * .5f,
                                 (area.min_y + area.max_y) * .5f, start.position.z}, 0.f};
            const FormationFootprint footprint{area.max_y - area.min_y, area.max_x - area.min_x};
            if (SweepLimit(start, end, size, obstacle, footprint) >= .99999f &&
                !RectanglesOverlap(end, size, obstacle, footprint))
                continue;
            if (TerrainBlocksMovement(area))
                return false;
            if (TerrainIsCrossing(area) &&
                std::ranges::any_of(w.regiments, [&](const auto &other) {
                    if (other.id == regiment->id || other.units.empty() || VacatesMarchLane(w, *regiment, end, other))
                        return false;
                    const auto footprint_other = Footprint(other);
                    const bool group_member =
                        std::ranges::find(moving, &other) != moving.end();
                    const Pose other_start{other.pose.position + (group_member ? offset : Vec3{}),
                                          other.pose.yaw};
                    const Pose other_end{other_start.position + (group_member ? delta : Vec3{}),
                                         other.pose.yaw};
                    return SweepLimit(other_start, other_end, footprint_other,
                                      obstacle, footprint) < .99999f ||
                        RectanglesOverlap(other_end, footprint_other, obstacle, footprint);
                }))
                return false;
        }
    }
    return true;
}
} // namespace
bool CanTranslateFormationGroup(const World &w, std::span<const RegimentId> members, Vec3 delta) {
    const auto moving = TranslationMembers(w, members);
    return !moving.empty() && Finite(delta) && GroupSegmentClear(w, moving, {}, delta);
}
std::optional<FormationRouteConflict> FirstFormationRouteConflict(
    std::span<const TimedFormationPose> a, std::span<const TimedFormationPose> b) {
    const auto valid = [](std::span<const TimedFormationPose> path) {
        if (path.empty() || path.front().seconds != 0.f)
            return false;
        float previous = -1.f;
        for (const auto& p : path) {
            if (!std::isfinite(p.seconds) || p.seconds <= previous || !Finite(p.pose) ||
                !std::isfinite(p.footprint.width_m) || !std::isfinite(p.footprint.depth_m) ||
                p.footprint.width_m <= 0.f || p.footprint.depth_m <= 0.f)
                return false;
            previous = p.seconds;
        }
        return true;
    };
    if (!valid(a) || !valid(b))
        return {};
    const auto sample = [](std::span<const TimedFormationPose> route, size_t i, float t) {
        const auto &p = route[i];
        if (i + 1 == route.size())
            return p.pose;
        const auto &q = route[i + 1];
        const float fraction = std::clamp((t - p.seconds) / (q.seconds - p.seconds), 0.f, 1.f);
        return Pose{p.pose.position + (q.pose.position - p.pose.position) * fraction,
                    p.pose.yaw + Angle(q.pose.yaw - p.pose.yaw) * fraction};
    };
    const auto interval_size = [](FormationFootprint size, Pose from, Pose to) {
        // Enclose a short turning arc at its midpoint orientation.
        const float padding = std::hypot(size.depth_m, size.width_m) *
                              std::abs(Angle(to.yaw - from.yaw)) * .5f;
        return FormationFootprint{size.width_m + padding, size.depth_m + padding};
    };
    size_t i = 0, j = 0;
    float time = 0.f;
    while (i + 1 < a.size() || j + 1 < b.size()) {
        const float next_a = i + 1 < a.size() ? a[i + 1].seconds : std::numeric_limits<float>::infinity();
        const float next_b = j + 1 < b.size() ? b[j + 1].seconds : std::numeric_limits<float>::infinity();
        const float next = std::min(next_a, next_b);
        if (next > time) {
            const Pose a0 = sample(a, i, time), a1 = sample(a, i, next);
            const Pose b0 = sample(b, j, time), b1 = sample(b, j, next);
            const Pose start{a0.position, a0.yaw + Angle(a1.yaw - a0.yaw) * .5f};
            const Pose obstacle{b0.position, b0.yaw + Angle(b1.yaw - b0.yaw) * .5f};
            const Pose end{a1.position - (b1.position - b0.position), start.yaw};
            const auto af = interval_size(a[i].footprint, a0, a1);
            const auto bf = interval_size(b[j].footprint, b0, b1);
            const auto fraction = SweepLimit(start, end, af, obstacle, bf);
            if (fraction < .99999f || RectanglesOverlap(end, af, obstacle, bf)) {
                const auto centre0 = (a0.position + b0.position) * .5f;
                const auto centre1 = (a1.position + b1.position) * .5f;
                return FormationRouteConflict{time + (next - time) * fraction,
                    centre0 + (centre1 - centre0) * fraction};
            }
        }
        i += next == next_a;
        j += next == next_b;
        time = next;
    }
    if (RectanglesOverlap(a.back().pose, a.back().footprint, b.back().pose, b.back().footprint))
        return FormationRouteConflict{time, (a.back().pose.position + b.back().pose.position) * .5f};
    return {};
}
PathResult FindFormationGroupRoute(const NavigationService &nav, const World &w,
                                   std::span<const RegimentId> members, Vec3 delta) {
    const auto moving = TranslationMembers(w, members);
    if (moving.empty() || !Finite(delta))
        return {Status::NoPath, {}};
    const auto &lead = *moving.front();
    const auto clear = [&](Pose from, Pose to) {
        return GroupSegmentClear(w, moving, from.position - lead.pose.position,
                                 to.position - from.position);
    };
    auto result = nav.FindPath({lead.pose, lead.pose.position + delta, Footprint(lead),
                                lead.pose.yaw, {}, true, true, clear});
    if (result.status != Status::Ok || result.waypoints.empty())
        return {Status::NoPath, {}};
    std::vector<Pose> path;
    auto previous = lead.pose;
    for (const auto &point : result.waypoints) {
        if (!Finite(point) || !clear(previous, point))
            return {Status::NoPath, {}};
        if (Distance(previous.position, point.position) > .00001f)
            path.push_back({point.position, lead.pose.yaw});
        previous = point;
    }
    if (Distance(previous.position, lead.pose.position + delta) > .001f)
        return {Status::NoPath, {}};
    if (path.empty())
        path.push_back(previous);
    return {Status::Ok, std::move(path)};
}

std::vector<FormationTranslation> ActiveFormationTranslations(const World &w) {
    std::map<std::tuple<int32_t, OfficerId, uint64_t, Tick>, FormationTranslation> by_gesture;
    for (const auto &r : w.regiments)
        if (r.order && r.order->type == OrderType::MoveTo && r.order->maneuver_group)
            by_gesture[{r.team, r.order->issuer, r.order->maneuver_group,
                        r.order->delivery_tick}].members.push_back(r.id);
    std::vector<FormationTranslation> result;
    for (auto &[key, plan] : by_gesture) {
        (void)key;
        const auto &lead = *FindRegiment(w, plan.members.front());
        plan.delta = lead.order->point - lead.pose.position;
        if (plan.members.size() < 2 || Length(plan.delta) <= .001f ||
            !std::ranges::all_of(plan.members, [&](RegimentId id) {
                const auto &r = *FindRegiment(w, id);
                return CanShareTranslation(w, r) && r.order->status == OrderStatus::Active &&
                    (!r.order->expiry_tick || w.tick < r.order->expiry_tick) &&
                    Distance(r.order->point - r.pose.position, plan.delta) <= .001f;
            }))
            continue;
        result.push_back(std::move(plan));
    }
    return result;
}
void InitializeFormations(World &w) {
    for (auto &r : w.regiments) {
        if (r.wall_detachment) {
            for (const auto id : r.units) {
                auto &unit = *FindUnit(w, id);
                unit.slot_index = uint32_t(r.slots.size());
                r.slots.push_back(unit.pose);
            }
            continue;
        }
        const bool battery = IsArtilleryBattery(w, r);
        if (battery) {
            r.formation.columns = uint32_t(r.units.size());
            r.formation.slot_stagger = 0.f;
            r.deployment_ticks = 0;
        } else if (IsDeploying(w, r)) {
            r.formation = TravelColumnFormation(r.formation);
            if (!r.units.empty())
                r.formation.columns = std::min(r.formation.columns, uint32_t(r.units.size()));
        } else if (r.loose_skirmish) {
            OpenSkirmishSpacing(r.formation);
        }
        r.slots = BuildFormationSlots(r.formation, r.pose, uint32_t(r.units.size()));
        const bool magic_ring = FaceMagicRingSlots(w, r);
        auto ranks = RankMembers(w, r);
        PrioritizeRanks(w, r, ranks);
        CenterCommandRanks(w, r, ranks);
        for (size_t i = 0; i < ranks.size(); ++i) {
            auto *u = ranks[i];
            u->slot_index = uint32_t(i);
            u->slot = r.slots[i];
            if (battery || u->pose == r.pose)
                u->pose = u->slot;
            if (magic_ring)
                FaceMagicCircleCenter(u->pose, r.pose.position);
        }
    }
}
bool IsDeploying(const World &w, const RegimentState &r) {
    return w.scenario.rules.regiment_tactics && w.tick < r.deployment_ticks;
}

bool IsRecoveringFromMelee(const World &w, const RegimentState &r) {
    return w.tick < r.melee_recovery_until && !r.units.empty() && !r.melee_engaged &&
           !r.panic && !r.pursuit_target && !IsWithdrawing(r.ai_action);
}

void CompleteDeployments(World &w) {
    if (!w.scenario.rules.regiment_tactics)
        return;
    for (auto &r : w.regiments) {
        if (!r.deployment_ticks || IsDeploying(w, r))
            continue;
        r.deployment_ticks = 0;
        if (r.units.empty())
            continue;
        const auto authored =
            std::ranges::lower_bound(w.scenario.regiments, r.id, {}, &RegimentSpec::id);
        if (authored == w.scenario.regiments.end() || authored->id != r.id)
            continue;
        auto formation = authored->formation;
        formation.columns = std::min(formation.columns, uint32_t(r.units.size()));
        ReformRegiment(w, r.id, formation);
        r.decision_tick = 0;
    }
}

namespace {
bool ValidReformShape(FormationSpec s) {
    return s.columns && std::isfinite(s.spacing_m) && s.spacing_m > 0 &&
           std::isfinite(s.body_radius_m) && s.body_radius_m > 0 &&
           s.shape <= FormationShape::Avalanche && ValidSlotStagger(s.slot_stagger);
}

bool AllowsAuthoredReform(const World &w, const RegimentState &r, const FormationSpec &s) {
    if (s.shape == FormationShape::Testudo && r.disallow_testudo)
        return false;
    const auto authored = std::ranges::lower_bound(w.scenario.regiments, r.id, {}, &RegimentSpec::id);
    if (authored == w.scenario.regiments.end() || authored->id != r.id)
        return s.shape != FormationShape::Avalanche;
    if (authored->formation.shape != FormationShape::Avalanche)
        return s.shape != FormationShape::Avalanche;
    if (s.shape == FormationShape::Avalanche)
        return true;
    const auto column = TravelColumnFormation(authored->formation);
    return s.shape == column.shape && s.columns <= column.columns &&
           s.spacing_m == column.spacing_m && s.body_radius_m == column.body_radius_m &&
           s.slot_stagger == column.slot_stagger;
}

FormationSpec EffectiveReform(const World &w, const RegimentState &r, FormationSpec s) {
    if (IsArtilleryBattery(w, r)) {
        // A battery uses one rank even when the order was generated for infantry.
        // Keep each gun's clearance from the authored battery layout.
        s.columns = std::max(1u, uint32_t(std::ranges::count_if(r.units, [&](UnitId member) {
            const auto *unit = FindUnit(w, member);
            return unit && unit->alive;
        })));
        s.spacing_m = r.formation.spacing_m;
        s.body_radius_m = r.formation.body_radius_m;
        s.slot_stagger = 0.f;
    }
    if (r.loose_skirmish && !IsDeploying(w, r))
        OpenSkirmishSpacing(s);
    return s;
}
} // namespace

bool CanReformRegimentHere(const World &w, const RegimentState &r, FormationSpec formation) {
    if (r.wall_detachment || !ValidReformShape(formation) || !AllowsAuthoredReform(w, r, formation))
        return false;
    RegimentState candidate;
    candidate.id = r.id;
    candidate.pose = r.pose;
    candidate.formation = EffectiveReform(w, r, formation);
    for (auto id : r.units)
        if (const auto *unit = FindUnit(w, id); unit && unit->alive)
            candidate.units.push_back(id);
    if (candidate.units.empty())
        return false;

    const auto size = Footprint(candidate);
    if (const auto &field = w.scenario.field_bounds) {
        const auto forward = Forward(r.pose.yaw);
        const auto right = Right(r.pose.yaw);
        const float x_extent = .5f * (std::abs(forward.x) * size.depth_m + std::abs(right.x) * size.width_m);
        const float y_extent = .5f * (std::abs(forward.y) * size.depth_m + std::abs(right.y) * size.width_m);
        if (std::abs(r.pose.position.x) + x_extent > field->half_width_m ||
            std::abs(r.pose.position.y) + y_extent > field->half_height_m)
            return false;
    }
    for (const auto &area : w.scenario.obstacles) {
        if (!TerrainBlocksMovement(area))
            continue;
        const Pose obstacle{{(area.min_x + area.max_x) * .5f, (area.min_y + area.max_y) * .5f, 0.f}, 0.f};
        if (RectanglesOverlap(candidate.pose, size, obstacle,
                              {area.max_y - area.min_y, area.max_x - area.min_x}))
            return false;
    }
    return FormationRouteSegmentClear(w, candidate, candidate.pose);
}

Status ReformRegiment(World &w, RegimentId id, FormationSpec s) {
    if (!ValidReformShape(s))
        return Status::InvalidInput;
    auto *r = FindRegiment(w, id);
    if (!r)
        return Status::NotFound;
    if (r->wall_detachment)
        return Status::Conflict;
    if (!AllowsAuthoredReform(w, *r, s))
        return Status::InvalidInput;
    const bool siege_open_order = w.scenario.fortress && s.shape == FormationShape::OpenOrder;
    if (s.shape != r->formation.shape && s.shape != FormationShape::Rectangle && ((r->loose_skirmish && !siege_open_order) ||
        std::ranges::any_of(w.scenario.units, [&](const UnitSpec &unit) {
            return unit.regiment == r->id && !CanUseFormationShape(s.shape, unit);
        })))
        return Status::InvalidInput;
    s = EffectiveReform(w, *r, s);
    if (IsDeploying(w, *r) && (s.columns > r->formation.columns ||
                              s.spacing_m != r->formation.spacing_m ||
                              s.body_radius_m != r->formation.body_radius_m ||
                              s.slot_stagger != r->formation.slot_stagger ||
                              s.shape != r->formation.shape))
        return Status::Conflict;
    const bool special_layout = r->formation.shape != FormationShape::Rectangle ||
                                s.shape != FormationShape::Rectangle;
    const bool changed_shape = r->formation.shape != s.shape;
    const bool changed_frontage = r->formation.columns != s.columns;
    const bool changed_formation = r->formation != s;
    const bool changed_layout = changed_formation || r->slots.size() != r->units.size();
    if (changed_layout)
        r->march_lane.reset();
    if (changed_formation)
        r->march_corridor.reset();
    if (changed_shape) {
        if (r->follow_position == RegimentFollowPosition::FrontRank && s.shape != FormationShape::Rectangle)
            ClearRegimentFollowing(w, r->following_officer);
        r->brace_ready_tick = 0;
        r->braced = false;
        r->charge_runup_m = 0.f;
        r->route.clear();
        r->waypoint = 0;
        r->decision_tick = 0;
    }
    const bool contact_just_ended = r->separate_since && r->separate_since == w.tick;
    r->formation = s;
    std::erase_if(r->units, [&](auto id) {
        auto *u = FindUnit(w, id);
        return !u || !u->alive;
    });
    r->slots = BuildFormationSlots(s, r->pose, uint32_t(r->units.size()));
    FaceMagicRingSlots(w, *r);
    auto rank_order = RankMembers(w, *r);
    if (changed_shape) {
        MatchNearestSlots(r->slots, rank_order);
    } else if (special_layout) {
        // Retain perimeter and rank order when survivors close the old vacancies.
        std::ranges::stable_sort(rank_order, {}, &UnitState::slot_index);
    } else if ((changed_layout || contact_just_ended) && w.scenario.rules.regiment_tactics &&
        w.scenario.rules.local_melee) {
        // Rear-rank replacements may already be on the front when contact breaks.
        // Keep the physical order of each new rank so neighbors can refill without crossing.
        SortPhysicalRanks(r->pose, s.columns, rank_order);
        if (changed_frontage && r->rank_layout == RankPriority::Automatic &&
            !r->center_command_ranks && !UsesLinearInfantry(w, *r))
            PreferShorterReformPaths(*r, rank_order);
    } else if (r->rank_layout != RankPriority::Automatic) {
        std::ranges::stable_sort(rank_order, {}, &UnitState::slot_index);
    }
    PrioritizeRanks(w, *r, rank_order);
    if (r->rank_layout != RankPriority::Automatic && s.shape == FormationShape::Rectangle) {
        const auto right = Right(r->pose.yaw);
        for (size_t first = 0; first < rank_order.size(); first += s.columns) {
            const auto last = std::min(rank_order.size(), first + s.columns);
            // A partial old rank may supply soldiers from both edges. Keep their
            // lateral order in the new rank to avoid paths crossing the entire line.
            std::stable_sort(rank_order.begin() + first, rank_order.begin() + last, [&](const auto *a, const auto *b) {
                return Dot(RankPosition(*a), right) < Dot(RankPosition(*b), right);
            });
        }
    }
    for (size_t i = 0; i < rank_order.size(); ++i) {
        auto *u = rank_order[i];
        u->slot_index = uint32_t(i);
        if (!HasReservedGateGuardPost(w, *u))
            u->slot = r->slots[i];
    }
    r->ranged_gap_since = 0;
    return Status::Ok;
}

void CloseCasualtyGaps(World &w, RegimentState &r, bool preserve_march_lane) {
    // Moving a surviving gun off its post would interrupt its firing cycle.
    if (r.wall_detachment || std::ranges::any_of(r.units, [&](UnitId id) {
            return FindUnit(w, id)->platform == BattlePlatform::FieldGun;
        })) {
        r.ranged_gap_since = 0;
        return;
    }
    auto formation = r.formation;
    formation.columns = std::min(formation.columns, uint32_t(r.units.size()));
    const auto refile = [&] {
        const auto corridor = r.march_corridor;
        if (ReformRegiment(w, r.id, formation) == Status::Ok && corridor && !r.march_corridor) {
            // Casualties can only narrow the current layout. The column still
            // uses its original deployment width after the survivors gather.
            r.march_corridor = MarchCorridor{corridor->deploy_columns, true};
        }
    };
    if (!preserve_march_lane) {
        refile();
    } else if (CanReformRegimentHere(w, r, formation)) {
        // The smaller footprint still fits the existing detour.
        auto march_lane = std::move(r.march_lane);
        refile();
        r.march_lane = std::move(march_lane);
    }
}

namespace {
float UnitTerrainSweep(const World &w, std::span<const Obstacle> obstacles,
                       Vec3 start, Vec3 destination, float radius, bool flying = false) {
    const float left = std::min(start.x, destination.x) - radius;
    const float right = std::max(start.x, destination.x) + radius;
    const float bottom = std::min(start.y, destination.y) - radius;
    const float top = std::max(start.y, destination.y) + radius;
    float fraction = 1;
    for (const auto &box : obstacles) {
        if (right <= box.min_x || left >= box.max_x || top <= box.min_y || bottom >= box.max_y ||
            !TerrainBlocksMovement(box) ||
            (flying && FlightClearsTerrain(std::min(start.z, destination.z), box, w)))
            continue;
        const Pose obstacle{{(box.min_x + box.max_x) * .5f, (box.min_y + box.max_y) * .5f, start.z}, 0};
        fraction = std::min(fraction, SweepLimit({start, 0}, {destination, 0}, {2 * radius, 2 * radius},
                                                obstacle, {box.max_y - box.min_y, box.max_x - box.min_x}));
    }
    return fraction;
}
} // namespace

float UnitTerrainLimit(const World &w, Vec3 start, Vec3 destination, float radius, bool flying) {
    return UnitTerrainSweep(w, w.scenario.obstacles, start, destination, radius, flying);
}
Status SetSkirmishers(World &w, RegimentId id, bool enabled) {
    auto *r = FindRegiment(w, id);
    if (!r)
        return Status::NotFound;
    if (!w.scenario.rules.local_melee || r->skirmisher_count == 0 ||
        (enabled && (IsDeploying(w, *r) || !Commander(w, id))))
        return Status::InvalidInput;
    r->skirmishers_enabled = enabled;
    return Status::Ok;
}

void UpdateSkirmishers(World &w) {
    for (auto &r : w.regiments) {
        if (!r.skirmisher_count)
            continue;
        const bool can_detach = r.skirmishers_enabled && !r.panic && !IsDeploying(w, r) &&
                                Commander(w, r.id);
        uint32_t remaining = can_detach ? r.skirmisher_count : 0;
        for (auto i = r.units.rbegin(); i != r.units.rend(); ++i) {
            auto &u = *FindUnit(w, *i);
            if (!u.alive || !u.archer || u.platform != BattlePlatform::None)
                continue;
            const bool detached = remaining > 0 && u.control != ControlMode::PlayerControlled;
            if (detached)
                --remaining;
            if (detached == u.skirmisher)
                continue;
            u.skirmisher_returning = u.skirmisher && u.control != ControlMode::PlayerControlled;
            u.skirmisher = detached;
            u.bypassing = false;
            u.contact_travel = {};
        }
    }
}

static float FormationSpeedAtPace(const World &w, const RegimentState &r, OrderType action, float pace,
                                  bool synchronized) {
    float speed = r.speed;
    float engine_limit = std::numeric_limits<float>::max();
    for (auto id : r.units) {
        const auto *u = FindUnit(w, id);
        if (!u || !u->alive)
            continue;
        if (u->platform == BattlePlatform::Ballista)
            return 0.f;
        if (!u->skirmisher && u->control != ControlMode::PlayerControlled) {
            const float dragon_speed = u->pose.position.z > 0.f
                ? DragonFlightSpeedScale(*u) : DragonGroundSpeedScale(*u);
            speed = std::min(speed, u->speed * dragon_speed);
            if (IsSiegeEngine(u->platform))
                engine_limit = std::min(engine_limit, SiegeTravelLimit(u->platform, u->field_gun_class));
        }
    }
    const float scale = !synchronized && AllowsPresenceMarch(r, action)
        ? 1.f + GetOfficerPresence(w, r.id).MarchSpeed() : 1.f;
    speed = std::min(speed * pace * scale, engine_limit);
    if (!r.panic && !w.siege_equipment.empty())
        speed = std::min(speed, SiegeEquipmentTravelLimit(w, r.id));
    if (!r.panic) {
        switch (r.formation.shape) {
        case FormationShape::Square: speed *= .60f; break;
        case FormationShape::Testudo: speed *= .55f; break;
        case FormationShape::Circle: speed *= .70f; break;
        default: break;
        }
    }
    speed *= MagicMovementMultiplier(w, r.id);
    if (!r.panic && r.hero.march_until > w.tick)
        speed *= 1.2f;
    if (!w.scenario.rules.regiment_tactics)
        return speed;
    return speed * (1.f - .35f * r.fatigue) * (r.disordered ? .70f : 1.f);
}
float FormationTravelSpeed(const World &w, const RegimentState &r) {
    const float speed = FormationSpeedAtPace(w, r, r.ai_action, PaceMultiplier(w, r), SynchronizedMarch(r));
    if (!r.panic && r.follow_position != RegimentFollowPosition::BehindOfficer)
        if (const auto *officer = FindUnit(w, r.following_officer); officer && officer->alive) {
            const float sustainable = std::min(speed, .85f * officer->speed);
            return officer->rear_rank_march ? std::min(sustainable, Length(officer->desired_velocity))
                                           : sustainable;
        }
    return speed;
}
float FormationTravelSpeed(const World &w, const RegimentState &r, OrderType type, MovementPace pace) {
    return PreviewManeuverTravelSpeed(w, r, type, pace, SynchronizedMarch(r));
}
float PreviewManeuverTravelSpeed(const World &w, const RegimentState &r, OrderType type, MovementPace pace,
                                 bool synchronized) {
    return FormationSpeedAtPace(w, r, type, type == OrderType::FallBack ? .5f : OrderedPaceMultiplier(pace),
                                synchronized);
}
bool PreserveFallbackFacing(const World &world, const RegimentState &regiment, Vec3 destination) {
    if (!world.scenario.rules.regiment_tactics)
        return true;
    const auto *lead = regiment.units.empty() ? nullptr : FindUnit(world, regiment.units.front());
    return lead && lead->troop != UnitTroop::Mounted && lead->platform == BattlePlatform::None &&
           Distance(regiment.pose.position, destination) <= 4.f;
}

namespace {
float HalfExtent(Pose pose, FormationFootprint size, Vec3 axis) {
    return .5f * (std::abs(Dot(Forward(pose.yaw), axis)) * size.depth_m +
                  std::abs(Dot(Right(pose.yaw), axis)) * size.width_m);
}

bool SeparatesOverlappingAlly(Pose start, Pose end, FormationFootprint size,
                             Pose ally, FormationFootprint other_size) {
    // Fixed orientation makes the four separating-axis projections linear over the step.
    // Move outward on a least-penetrating axis, without closing on any of the others.
    if (start.yaw != end.yaw)
        return false;
    float least = std::numeric_limits<float>::max();
    float outward_at_least = 0.f;
    for (const Vec3 axis : {Forward(start.yaw), Right(start.yaw), Forward(ally.yaw), Right(ally.yaw)}) {
        const float offset = Dot(start.position - ally.position, axis);
        const float travel = Dot(end.position - start.position, axis);
        if (offset * travel < -1e-7f)
            return false;
        const float penetration = HalfExtent(start, size, axis) + HalfExtent(ally, other_size, axis) -
                                  std::abs(offset);
        if (penetration <= .00001f)
            return false;
        if (penetration < least) {
            least = penetration;
            outward_at_least = std::abs(travel);
        } else if (penetration == least) {
            outward_at_least = std::max(outward_at_least, std::abs(travel));
        }
    }
    return outward_at_least > .00001f;
}

bool ActiveMarch(const RegimentState &r) {
    return r.ai_action == OrderType::MoveTo && r.order && r.order->type == OrderType::MoveTo &&
           r.order->status == OrderStatus::Active && r.waypoint < r.route.size() && !r.panic;
}

bool ManuallyLedMarch(const World &world, const RegimentState &r) {
    const auto *controlled = world.controlled ? FindUnit(world, world.controlled) : nullptr;
    return r.following_officer || (controlled && controlled->regiment == r.id);
}

Vec3 AlliedRankRejoinGoal(const World &world, Vec3 from, Vec3 goal, float radius,
                         std::span<const FormationBlock> allies, std::span<const Obstacle> terrain) {
    Vec3 waypoint = goal;
    float best = std::numeric_limits<float>::max();
    for (const auto &ally : allies) {
        const Pose start{from, ally.pose.yaw}, end{goal, ally.pose.yaw};
        const FormationFootprint body{2.f * radius, 2.f * radius};
        if (SweepLimit(start, end, body, ally.pose, ally.footprint) >= .99999f ||
            RectanglesOverlap(end, body, ally.pose, ally.footprint))
            continue;

        const auto forward = Forward(ally.pose.yaw), right = Right(ally.pose.yaw);
        const float depth = .5f * ally.footprint.depth_m + 2.f * radius + .08f;
        const float width = .5f * ally.footprint.width_m + 2.f * radius + .08f;
        const auto offset = from - ally.pose.position;
        const float x = Dot(offset, forward), y = Dot(offset, right);
        // Take a corner of the nearest face when the figure is already among these ranks.
        // A visibility sweep starting inside their footprint would rule out every escape.
        const bool inside = std::abs(x) < .5f * ally.footprint.depth_m + radius + .01f &&
                            std::abs(y) < .5f * ally.footprint.width_m + radius + .01f;
        const bool depth_face = depth - std::abs(x) <= width - std::abs(y);
        // Back out along the open face before stepping sideways. At body contact,
        // cutting to its corner diagonally can take the figure into the next rank.
        if (inside) {
            const auto exit = depth_face ? from + forward * (std::copysign(depth, x) - x)
                                         : from + right * (std::copysign(width, y) - y);
            const float cost = Distance(from, exit) + Distance(exit, goal);
            if (cost < best && UnitTerrainSweep(world, terrain, from, exit, radius) >= 1.f) {
                waypoint = exit;
                best = cost;
            }
            continue;
        }
        const auto center = ally.pose.position;
        const auto along = forward * depth, across = right * width;
        const std::array corners{center - along - across, center - along + across,
                                 center + along + across, center + along - across};
        const auto clear = [&](Vec3 a, Vec3 b) {
            return SweepLimit({a, ally.pose.yaw}, {b, ally.pose.yaw}, body,
                              ally.pose, ally.footprint) >= .99999f &&
                   UnitTerrainSweep(world, terrain, a, b, radius) >= 1.f;
        };
        const auto on_field = [&](Vec3 corner) {
            const auto &bounds = world.scenario.field_bounds;
            return !bounds || (std::abs(corner.x) + radius <= bounds->half_width_m &&
                               std::abs(corner.y) + radius <= bounds->half_height_m);
        };
        std::array<bool, 4> exit_visible{};
        for (size_t i = 0; i < corners.size(); ++i)
            exit_visible[i] = on_field(corners[i]) && clear(corners[i], goal);
        for (size_t i = 0; i < corners.size(); ++i) {
            const auto corner = corners[i];
            const float travel = Distance(from, corner);
            if (travel < .12f || travel >= best || !on_field(corner) || !clear(from, corner))
                continue;
            // Compare complete routes. A corner behind the figure can become visible again
            // while following an edge, but returning to it no longer shortens the route.
            float cost = exit_visible[i] ? travel + Distance(corner, goal) : best;
            for (const size_t j : {(i + 1) % corners.size(), (i + 3) % corners.size()})
                if (exit_visible[j] && clear(corner, corners[j]))
                    cost = std::min(cost, travel + Distance(corner, corners[j]) + Distance(corners[j], goal));
            if (cost < best) {
                waypoint = corner;
                best = cost;
            }
        }
    }
    return waypoint;
}

float FormationMotionLimit(const World &w, const RegimentState &r, Pose start, Pose destination,
                           FormationFootprint footprint, const RegimentState **blocker = nullptr,
                           const Pose *march_arrival = nullptr) {
    float fraction = w.magic_effects.empty() ? 1.f : FireWallMovementLimit(w, start, destination, footprint);
    const bool ram_escort = RamHasTravelPriority(w, r.id);
    // Both marches and assaults use the same formation planner. Check the
    // whole current leg when deciding if a withdrawal clears it.
    const Pose leg_end = r.waypoint < r.route.size() ? r.route[r.waypoint] : destination;
    for (const auto &other : w.regiments) {
        if (other.id != r.id && !other.units.empty() && !FlightSeparates(r, other) &&
            (!ram_escort || other.team != r.team) &&
            (!r.panic || !w.scenario.rules.regiment_tactics || other.team != r.team)) {
            const auto size = Footprint(other);
            const float limited = SweepLimit(start, destination, footprint, other.pose, size);
            if (limited < 1.f && VacatesMarchLane(w, r, leg_end, other))
                continue;
            if (limited < 1.f && march_arrival && other.team == r.team) {
                if (!RectanglesOverlap(*march_arrival, footprint, other.pose, size)) {
                    if (CanPassAlliedFormation(w, r, other))
                        continue;
                } else if (r.order && r.order->facing &&
                           Distance(destination.position, march_arrival->position) > r.formation.spacing_m &&
                           CrossingAllyLeavesStation(w, r, *march_arrival, other)) {
                    // Hold at least one file short until the exact destination is clear.
                    continue;
                }
            }
            if (limited == 0.f && other.team == r.team && ActiveMarch(r) &&
                SeparatesOverlappingAlly(start, destination, footprint, other.pose, size))
                continue;
            if (limited < fraction || (blocker && limited == 0.f && other.team != r.team)) {
                fraction = limited;
                if (blocker)
                    *blocker = &other;
            }
        }
    }
    for (const auto &box : w.scenario.obstacles) {
        if (r.flight_capable && FlightClearsTerrain(start.position.z, box, w))
            continue;
        if (TerrainIsCrossing(box) &&
            !TerrainAreaOverlaps(box, start, footprint.depth_m * .5f, footprint.width_m * .5f) &&
            TerrainAreaOverlaps(box, destination, footprint.depth_m * .5f, footprint.width_m * .5f)) {
            const auto occupied = std::ranges::find_if(w.regiments, [&](const auto &other) {
                const auto size = Footprint(other);
                return other.id != r.id && !other.units.empty() &&
                    !VacatesMarchLane(w, r, leg_end, other) &&
                    TerrainAreaOverlaps(box, other.pose, size.depth_m * .5f, size.width_m * .5f);
            });
            if (occupied != w.regiments.end()) {
                if (!blocker)
                    return 0.f;
                if (fraction > 0.f || !*blocker)
                    *blocker = &*occupied;
                fraction = 0.f;
            }
        }
        if (!TerrainBlocksMovement(box))
            continue;
        const Pose obstacle{{(box.min_x + box.max_x) * .5f, (box.min_y + box.max_y) * .5f,
                             start.position.z}, 0};
        const FormationFootprint size{box.max_y - box.min_y, box.max_x - box.min_x};
        const auto limited = SweepLimit(start, destination, footprint, obstacle, size);
        if (limited <= fraction) {
            fraction = limited;
            if (blocker)
                *blocker = nullptr;
        }
    }
    return fraction;
}

bool ClearMarchStep(const World &, const RegimentState &, Pose from, Pose to,
                    UnitTroop, FormationFootprint);

Vec3 LooseSkirmishEscape(const World &world, const RegimentState &regiment, UnitTroop troop, float dt) {
    const bool mounted = troop == UnitTroop::Mounted && UsesMountedBowSkirmish(world, regiment);
    if ((!regiment.loose_skirmish && !mounted) || regiment.panic || regiment.disordered ||
        regiment.following_officer || IsDeploying(world, regiment) || IsWithdrawing(regiment.ai_action) ||
        (mounted && (regiment.ai_action == OrderType::MeleeAssault || regiment.ai_action == OrderType::Pursue)) ||
        (regiment.order && regiment.order->status == OrderStatus::Active && regiment.order->player_direct))
        return {};

    float threat_gap = 7.f;
    if (regiment.long_range_skirmish) {
        const auto *order = regiment.order ? &*regiment.order : nullptr;
        if (order && ((order->status == OrderStatus::Active && order->type != OrderType::Attack) ||
            (order->player_direct && order->status == OrderStatus::Completed && order->type == OrderType::MoveTo)))
            return {};
        float active_bow_range = 0.f;
        for (const auto id : regiment.units) {
            const auto &unit = *FindUnit(world, id);
            if (unit.archer && unit.ranged_weapon == RangedWeapon::Bow && HasProjectileAmmunition(world, unit))
                active_bow_range = std::max(active_bow_range, MaxProjectileRange(world, unit));
        }
        if (active_bow_range == 0.f)
            return {};
        threat_gap = .76f * active_bow_range;
    }

    const auto footprint = Footprint(regiment);
    const auto gap_to = [&](const RegimentState &enemy, Vec3 away, float distance) {
        return distance - HalfExtent(enemy.pose, Footprint(enemy), away) -
               HalfExtent(regiment.pose, footprint, away);
    };
    Vec3 escape{};
    float nearest_gap = threat_gap;
    for (const auto &enemy : world.regiments) {
        const bool assault = enemy.ai_action == OrderType::MeleeAssault && enemy.ai_target == regiment.id;
        if (enemy.team == regiment.team || enemy.units.empty() || (enemy.loose_skirmish && !assault) ||
            enemy.panic || enemy.disordered || IsWithdrawing(enemy.ai_action) || IsDeploying(world, enemy))
            continue;
        auto away = regiment.pose.position - enemy.pose.position;
        away.z = 0.f;
        const float distance = Length(away);
        if (distance < .001f)
            continue;
        away = away * (1.f / distance);
        const float gap = gap_to(enemy, away, distance);
        if (gap >= nearest_gap || Dot(Forward(enemy.pose.yaw), away) < .5f)
            continue;

        // Ignore turning waypoints and reacting to a line that is marching past this screen.
        bool closing = enemy.melee_engaged && enemy.melee_opponent == regiment.id;
        for (size_t next = enemy.waypoint; !closing && next < enemy.route.size(); ++next) {
            const auto travel = enemy.route[next].position - enemy.pose.position;
            const float length = std::hypot(travel.x, travel.y);
            if (length < .01f)
                continue;
            closing = Dot(travel, away) >= .5f * length;
            break;
        }
        if (!closing)
            continue;
        const size_t melee = size_t(std::ranges::count_if(enemy.units, [&](UnitId id) {
            const auto *unit = FindUnit(world, id);
            return unit && unit->alive && unit->control != ControlMode::PlayerControlled &&
                   !IsSiegeEngine(unit->platform) && (assault || IsElephant(unit->platform) ||
                       (!unit->archer && (!IsMountedArchery(*unit) || !unit->ammunition_remaining)));
        }));
        if (melee <= enemy.units.size() / 2 || FormationTravelSpeed(world, enemy) <= 0.f)
            continue;
        escape = away;
        nearest_gap = gap;
    }
    if (escape == Vec3{})
        return {};
    const float speed = FormationTravelSpeed(world, regiment);
    const auto origin = regiment.pose.position;
    const Vec3 lateral{-escape.y, escape.x, 0.f};
    constexpr float Diagonal = .70710678f;
    for (const auto direction : {escape, (escape + lateral) * Diagonal, (escape - lateral) * Diagonal,
                                 lateral, lateral * -1.f}) {
        const auto endpoint = origin + direction * (speed * dt);
        const float hill = world.scenario.hill
            ? HillUphillSpeedMultiplier(*world.scenario.hill, origin, endpoint, troop, speed) : 1.f;
        const float terrain = TerrainSpeedMultiplier(origin, endpoint, world.scenario.obstacles, troop, speed);
        const auto step = (endpoint - origin) * (hill * terrain);
        const bool draws_closer = std::ranges::any_of(world.regiments, [&](const RegimentState &enemy) {
            if (enemy.team == regiment.team || enemy.units.empty() || enemy.panic)
                return false;
            const Vec3 from_enemy{origin.x - enemy.pose.position.x, origin.y - enemy.pose.position.y, 0.f};
            if (Dot(step, from_enemy) >= 0.f)
                return false;
            const float distance = Length(from_enemy);
            return gap_to(enemy, from_enemy * (1.f / distance), distance) <= threat_gap;
        });
        if (!draws_closer && step != Vec3{} && ClearMarchStep(world, regiment, regiment.pose,
            {origin + step, regiment.pose.yaw}, troop, footprint))
            return step;
    }
    // Let the usual contact and melee handling take over when no escape step is safe.
    return {};
}

constexpr size_t MaxMarchLookahead = 32;

bool ClearMarchStep(const World &world, const RegimentState &r, Pose from, Pose to,
                    UnitTroop troop, FormationFootprint size) {
    if (const auto &bounds = world.scenario.field_bounds) {
        const auto inset = TerrainFieldInset(*bounds, to.yaw, size.depth_m * .5f, size.width_m * .5f);
        if (std::abs(to.position.x) > inset.x || std::abs(to.position.y) > inset.y)
            return false;
    }
    // A long shoulder probe may span a whole bridge, even when both endpoints are on land.
    for (const auto &area : world.scenario.obstacles) {
        if (!TerrainIsCrossing(area) || TerrainAreaOverlaps(area, from, size.depth_m * .5f, size.width_m * .5f))
            continue;
        const Pose center{{(area.min_x + area.max_x) * .5f, (area.min_y + area.max_y) * .5f, 0.f}, 0.f};
        if (SweepLimit(from, to, size, center, {area.max_y - area.min_y, area.max_x - area.min_x}) >= .99999f)
            continue;
        for (const auto &other : world.regiments) {
            if (other.id == r.id || other.units.empty())
                continue;
            const auto occupied = Footprint(other);
            if (TerrainAreaOverlaps(area, other.pose, occupied.depth_m * .5f, occupied.width_m * .5f))
                return false;
        }
    }
    return (!world.scenario.hill || (r.flight_capable && from.position.z >= 5.f) ||
            HillSegmentPassable(*world.scenario.hill, from.position, to.position, troop)) &&
           FormationMotionLimit(world, r, from, to, size) >= .99999f;
}

bool MarchNeedsRoom(const RegimentState &marching, Pose space, FormationFootprint size) {
    const auto formation = Footprint(marching);
    Pose from = marching.pose;
    const size_t count = std::min(marching.route.size() - marching.waypoint, MaxMarchLookahead);
    for (size_t i = 0; i < count; ++i) {
        const Pose to = marching.route[marching.waypoint + i];
        if (SweepLimit(from, to, formation, space, size) < .99999f)
            return true;
        from = to;
    }
    return false;
}

bool HasMarchPriority(const World &world, const RegimentState &a, const RegimentState &b) {
    const auto as = Footprint(a), bs = Footprint(b);
    for (const auto &area : world.scenario.obstacles) {
        if (!TerrainIsCrossing(area))
            continue;
        const bool a_inside = TerrainAreaOverlaps(area, a.pose, .5f * as.depth_m, .5f * as.width_m);
        const bool b_inside = TerrainAreaOverlaps(area, b.pose, .5f * bs.depth_m, .5f * bs.width_m);
        if (a_inside != b_inside)
            return a_inside;
    }
    if (a.order->priority != b.order->priority)
        return a.order->priority > b.order->priority;
    if (ManuallyLedMarch(world, b))
        return false;
    return a.id < b.id;
}

std::vector<Vec3> FindYieldPocket(const World &world, const RegimentState &r,
                                  const RegimentState &owner, UnitTroop troop, FormationFootprint size) {
    auto travel = r.pose.position - owner.pose.position;
    const size_t count = std::min(owner.route.size() - owner.waypoint, MaxMarchLookahead);
    for (size_t i = 0; i < count; ++i) {
        const auto ahead = owner.route[owner.waypoint + i].position - owner.pose.position;
        if (std::hypot(ahead.x, ahead.y) > .01f) {
            travel = ahead;
            break;
        }
    }
    const float distance = std::hypot(travel.x, travel.y);
    const Vec3 forward = distance > .01f ? Vec3{travel.x / distance, travel.y / distance, 0.f}
                                         : Forward(owner.pose.yaw);
    const Vec3 side{-forward.y, forward.x, 0.f};
    const auto owner_size = Footprint(owner);
    const float reach = HalfExtent(r.pose, size, side) + HalfExtent(owner.pose, owner_size, side) + .3f;
    const float offset = Dot(r.pose.position - owner.pose.position, side);
    const float near = offset >= 0.f ? 1.f : -1.f;
    const float back = 2.f * HalfExtent(r.pose, size, forward) + .3f;
    for (const float retreat : {0.f, back, 2.f * back}) {
        const Pose shoulder{r.pose.position + forward * retreat, r.pose.yaw};
        if (retreat && !ClearMarchStep(world, r, r.pose, shoulder, troop, size))
            continue;
        for (const float sign : {near, -near}) {
            const Pose pocket{shoulder.position + side * (sign * reach - offset), r.pose.yaw};
            if (!MarchNeedsRoom(owner, pocket, size) &&
                ClearMarchStep(world, r, shoulder, pocket, troop, size))
                return {shoulder.position, pocket.position, shoulder.position, r.pose.position};
        }
    }
    return {};
}

bool SameMarchLine(Pose pose, Pose lane, Vec3 side) {
    return std::abs(Angle(pose.yaw - lane.yaw)) < .0001f &&
           std::abs(Dot(pose.position - lane.position, side)) < .002f;
}

std::vector<Vec3> FindMarchDetour(const World &w, const RegimentState &regiment,
                                 Pose intended_step, Pose waypoint, UnitTroop troop,
                                 FormationFootprint footprint) {
    const auto start = regiment.pose;
    const auto delta = waypoint.position - start.position;
    const Vec3 horizontal{delta.x, delta.y, 0.f};
    const float distance = Length(horizontal);
    if (distance < .01f)
        return {};
    const auto direction = horizontal * (1.f / distance);
    const Vec3 sideways{-direction.y, direction.x, 0.f};
    const RegimentState *blocker = nullptr;
    float first = 1.f;
    for (const auto &other : w.regiments) {
        if (other.id == regiment.id || other.units.empty())
            continue;
        const auto fraction = SweepLimit(start, intended_step, footprint, other.pose, Footprint(other));
        if (fraction < first) {
            blocker = &other;
            first = fraction;
        }
    }
    // Enemy contact and closed terrain keep their existing hold/replan behavior.
    if (!blocker || blocker->team != regiment.team)
        return {};
    const auto size = Footprint(*blocker);
    const auto offset = blocker->pose.position - start.position;
    constexpr float clearance = .16f;
    const float forward = Dot(offset, direction) + HalfExtent(start, footprint, direction) +
                          HalfExtent(blocker->pose, size, direction) + clearance;
    if (forward <= 0.f || forward > 12.f)
        return {};
    // A grid route often represents one straight lane as many one-cell steps.
    // Rejoin within that same run, before the first route corner.
    float clear_run = distance;
    const size_t lookahead = std::min(regiment.route.size() - regiment.waypoint, MaxMarchLookahead);
    for (size_t i = 1; i < lookahead; ++i) {
        const auto pose = regiment.route[regiment.waypoint + i];
        const float along = Dot(pose.position - start.position, direction);
        if (along <= clear_run || !SameMarchLine(pose, waypoint, sideways))
            break;
        clear_run = along;
    }
    if (clear_run < forward)
        return {};
    const float shift = Dot(offset, sideways);
    const float side_extent = HalfExtent(start, footprint, sideways) +
                              HalfExtent(blocker->pose, size, sideways) + clearance;
    const float near_side = shift <= 0.f ? 1.f : -1.f;
    for (const float side : {near_side, -near_side}) {
        const float lateral = shift + side * side_extent;
        const float width = std::clamp(footprint.width_m * 2.f, 3.f, 8.f);
        if (std::abs(lateral) > width)
            continue;
        const Vec3 rejoin = start.position + delta * (forward / distance);
        const Vec3 shoulder = sideways * lateral;
        const auto clear = [&](std::span<const Vec3> points) {
            Pose from = start;
            for (const auto point : points) {
                const Pose to{point, start.yaw};
                if (!ClearMarchStep(w, regiment, from, to, troop, footprint))
                    return false;
                from = to;
            }
            return true;
        };
        // Clear the far edge of the ally before coming back into the lane.
        const float merge_distance = std::min(std::abs(lateral), clear_run - forward);
        std::vector<Vec3> points{start.position + shoulder, rejoin + shoulder,
                                 rejoin + delta * (merge_distance / distance)};
        if (clear(points))
            return points;
        if (merge_distance > 0.f) {
            points.back() = rejoin;
            if (clear(points))
                return points;
        }
    }
    return {};
}

void FinishMarchDetour(RegimentState &regiment, const MarchLane &lane) {
    const auto delta = lane.detour[1] - lane.detour[0];
    const Vec3 side{-delta.y, delta.x, 0.f};
    const auto length = Length(side);
    if (length < .01f)
        return;
    const auto end = lane.detour.back();
    const size_t limit = regiment.waypoint +
        std::min(regiment.route.size() - regiment.waypoint, MaxMarchLookahead);
    for (; regiment.waypoint < limit; ++regiment.waypoint) {
        const auto pose = regiment.route[regiment.waypoint];
        if (Dot(pose.position - end, delta) > .001f ||
            !SameMarchLine(pose, {end, lane.waypoint.yaw}, side * (1.f / length)))
            break;
    }
}
struct CommandRankApproach {
    const RegimentState *regiment{};
    RegimentFollowPosition position{RegimentFollowPosition::BehindOfficer};
};

CommandRankApproach ApproachingRank(World &w) {
    const auto *officer = FindUnit(w, w.controlled);
    if (!officer || !officer->alive || officer->platform != BattlePlatform::None || officer->time_skiff ||
        officer->dragon_body_wound_limit || std::ranges::any_of(w.regiments, [](const auto &r) { return bool(r.following_officer); }))
        return {};
    CommandRankApproach nearest;
    float best = std::numeric_limits<float>::max();
    for (auto &r : w.regiments) {
        if (r.units.empty() || !HasRectangularFiles(r) || r.panic || r.melee_engaged || IsDeploying(w, r) ||
            !IsHolding(r.ai_action) || r.waypoint < r.route.size()) {
            r.command_rank_released = false;
            continue;
        }
        const auto offset = officer->pose.position - r.pose.position;
        const auto size = Footprint(r.formation, uint32_t(r.slots.size()));
        const float spacing = r.formation.spacing_m;
        const float depth = Dot(offset, Forward(r.pose.yaw));
        const float front = size.depth_m * .5f - r.formation.body_radius_m;
        const float outside = std::abs(depth) - front;
        const float lateral = Dot(offset, Right(r.pose.yaw));
        const float outward_speed = Dot(officer->desired_velocity, Forward(r.pose.yaw)) * (depth < 0.f ? -1.f : 1.f);
        if (outside < -.35f || outside > 1.6f * spacing || std::abs(offset.z) > 1.f ||
            std::abs(lateral) > .5f * size.width_m + spacing) {
            r.command_rank_released = false;
            continue;
        }
        if (r.command_rank_released || outward_speed > .01f)
            continue;
        const float distance = outside * outside + lateral * lateral;
        if (distance >= best || !CanContinueRegimentFollow(w, officer->id, r.id))
            continue;
        const auto &lead = *FindUnit(w, r.units.front());
        if (lead.troop == UnitTroop::Mounted || lead.platform != BattlePlatform::None)
            continue;
        const float side_speed = Dot(officer->desired_velocity, Right(r.pose.yaw)) * (lateral < 0.f ? -1.f : 1.f);
        if (std::abs(lateral) > .5f * size.width_m && side_speed > .01f)
            continue;
        // Possessing someone already in an ordinary file is not a new approach.
        // Preserve files that have already opened for a walking officer.
        if (outside <= .36f && std::abs(lateral) <= .5f * size.width_m &&
            r.slots == BuildFormationSlots(r.formation, r.pose, uint32_t(r.slots.size())))
            continue;
        best = distance;
        nearest = {&r, depth < 0.f ? RegimentFollowPosition::RearRank : RegimentFollowPosition::FrontRank};
    }
    return nearest;
}

std::vector<RegimentEscort> RegimentEscorts(const World &w, const RegimentState *approached) {
    if (!w.command_state)
        return {};
    const auto &hierarchy = w.command_state->hierarchy;
    const auto active_rank = std::ranges::find_if(w.regiments, [](const auto &r) {
        return HasCommandFiles(r);
    });
    const auto *rear_rank = approached ? approached : active_rank != w.regiments.end() ? &*active_rank : ReadyRearRankRegiment(w);
    if (!w.scenario.rules.local_player_signals && !rear_rank)
        return {};
    const auto officer = [&](OfficerId id) -> const OfficerSpec * {
        const auto found = std::ranges::lower_bound(w.officers, id, {}, &OfficerSpec::id);
        return found != w.officers.end() && found->id == id ? &*found : nullptr;
    };
    std::vector<RegimentEscort> escorts;
    for (const auto &assignment : hierarchy.support) {
        const bool standard = assignment.duty == command::SupportDuty::StandardBearer;
        if (!standard && assignment.duty != command::SupportDuty::Musician)
            continue;
        const auto *leaf = command::FindNode(hierarchy, assignment.command);
        const auto *staff = officer(assignment.officer);
        if (!leaf || leaf->level != command::Level::Regiment || !staff ||
            staff->role != (standard ? 3u : 4u) ||
            (!w.scenario.rules.local_player_signals && leaf->regiment != rear_rank->id))
            continue;
        const auto *leader = officer(leaf->commander);
        const auto *commander = rear_rank && rear_rank->id == leaf->regiment
            ? FindUnit(w, w.controlled) : (leader ? FindUnit(w, leader->unit) : nullptr);
        const auto *member = standard ? FriendlyStandardCarrier(w, staff->unit) : FindUnit(w, staff->unit);
        if (!commander || !commander->alive ||
            (commander->regiment != leaf->regiment && (!rear_rank || rear_rank->id != leaf->regiment)) ||
            !member || !member->alive || member->regiment != leaf->regiment ||
            member->control != ControlMode::FormationControlled || member->skirmisher ||
            member->skirmisher_returning)
            continue;
        escorts.push_back({member, commander, standard ? 1.f : -1.f, 0.f});
    }
    std::ranges::sort(escorts, {}, [](const auto &escort) {
        return std::pair{escort.member->regiment, escort.member->id};
    });
    const auto repeated = std::ranges::unique(escorts, {}, &RegimentEscort::member);
    escorts.erase(repeated.begin(), repeated.end());
    std::array<unsigned, 2> rows{};
    RegimentId previous;
    for (auto &escort : escorts) {
        if (escort.member->regiment != previous) {
            previous = escort.member->regiment;
            rows = {};
        }
        escort.row = float(rows[escort.side > 0.f]++);
    }
    return escorts;
}

// Assign the command group real posts and move the displaced soldiers into the vacated files.
// The permanent slot indices stay intact, so releasing the officer restores the original formation.
void SetCommandFiles(World &w, RegimentState &r, RegimentFollowPosition position, std::span<const RegimentEscort> escorts) {
    const auto grid = RankGrid(r, w.controlled);
    auto posts = BuildFormationSlots(grid.formation, r.pose, grid.count);
    const auto columns = grid.formation.columns;
    const bool rear = position == RegimentFollowPosition::RearRank;
    const uint32_t first = rear ? (grid.count - 1) / columns * columns : 0u;
    const uint32_t occupied = std::min(columns, grid.count - first);
    const auto command_file = [&](uint32_t file) {
        if (file < occupied)
            return first + file;
        return rear ? file - occupied : grid.count - (file - occupied) - 1;
    };
    // Only the command row gains extra files. Borrow the missing posts from the opposite end
    // of a short row or narrow column, keeping the other ranks at their normal depth.
    const auto forward = Forward(r.pose.yaw), right_axis = Right(r.pose.yaw);
    const auto depth = float((grid.count - 1) / columns) * .5f * grid.formation.spacing_m;
    const auto row = r.pose.position + forward * (rear ? -depth : depth);
    for (uint32_t file = 0; file < grid.width; ++file) {
        const auto lateral = (float(file) - .5f * float(grid.width - 1)) * grid.formation.spacing_m;
        posts[command_file(file)] = {row + right_axis * lateral, r.pose.yaw};
    }
    // A guest officer contributes a virtual final owner and leaves every soldier with a real post.
    auto *officer = FindUnit(w, w.controlled);
    const auto commander = officer->regiment == r.id ? officer->slot_index : uint32_t(r.slots.size());
    std::vector<uint32_t> owners(grid.count);
    std::iota(owners.begin(), owners.end(), 0u);
    auto assigned = owners;
    const auto reserve = [&](uint32_t owner, uint32_t file) {
        const auto from = assigned[owner];
        assigned[owners[file]] = from;
        assigned[owner] = file;
        std::swap(owners[file], owners[from]);
    };
    reserve(commander, command_file(grid.middle));
    uint32_t left = grid.middle, right = grid.middle + 1;
    for (const auto &escort : escorts) {
        if (left == 0 && right >= grid.width)
            break;
        const auto file = (escort.side > 0 && right < grid.width) || left == 0 ? right++ : --left;
        reserve(escort.member->slot_index, command_file(file));
    }
    for (uint32_t i = 0; i < grid.count; ++i)
        if (owners[i] < r.slots.size())
            r.slots[owners[i]] = posts[i];
    if (r.following_officer && officer->regiment == r.id)
        officer->slot = r.slots[commander];
}

Pose EscortStation(const World &w, const RegimentState &r, const UnitState &member,
                   const RegimentEscort &escort) {
    const auto &leader = *escort.leader;
    const float radius = r.formation.body_radius_m;
    const float aside = std::max(1.15f, 2.f * radius + .35f);
    // Nearby posts are usable only on the designated side of the leader.
    if (leader.control == ControlMode::FormationControlled && escort.row == 0.f &&
        Dot(member.slot.position - leader.pose.position, Right(leader.pose.yaw)) * escort.side > radius &&
        Distance(leader.pose.position, member.slot.position) <= aside + .65f)
        return member.slot;
    auto station = leader.pose;
    if (r.follow_position == RegimentFollowPosition::RearRank && r.following_officer == leader.id) {
        station.yaw = r.pose.yaw;
        station.position = station.position + Right(station.yaw) * (escort.side * aside) -
                           Forward(station.yaw) * (escort.row * (2.f * radius + .55f));
    } else
        station.position = station.position + Right(station.yaw) * (escort.side * aside) -
                           Forward(station.yaw) * (.65f + escort.row * (2.f * radius + .55f));
    station.position.z = member.slot.position.z;
    if (const auto &bounds = w.scenario.field_bounds) {
        const float x = std::max(0.f, bounds->half_width_m - radius);
        const float y = std::max(0.f, bounds->half_height_m - radius);
        station.position.x = std::clamp(station.position.x, -x, x);
        station.position.y = std::clamp(station.position.y, -y, y);
    }
    return station;
}
} // namespace

static float FortressPassageWidth(const World &world, const FortressTransit &transit, Vec3 lateral) {
    const auto &bounds = world.scenario.siege_segments[transit.segment - 1].bounds;
    return std::abs(lateral.x) * (bounds.max_x - bounds.min_x) +
           std::abs(lateral.y) * (bounds.max_y - bounds.min_y);
}

bool UsesDaykanPassageFiles(const World &world, const FortressTransit &transit) {
    if (!world.scenario.fortress || !world.scenario.fortress->castle_town ||
        transit.entry.z != 0.f || transit.exit.z != 0.f)
        return false;
    const auto channel = transit.exit - transit.entry;
    const auto inverse = 1.f / Length(channel);
    return FortressPassageWidth(world, transit, {-channel.y * inverse, channel.x * inverse, 0.f}) < 4.f;
}

FortressPassageFiles FindFortressPassageFiles(const World &world, const RegimentState &regiment,
                                            const FortressTransit &transit, const LocalMelee *contact,
                                            std::span<const UnitId> ignored, bool inspect_ground_bodies) {
    const auto channel = transit.exit - transit.entry;
    const float length = Length(channel);
    const auto axis = channel * (1.f / length);
    const auto lateral = Vec3{-axis.y, axis.x, 0.f};
    const float width = FortressPassageWidth(world, transit, lateral);
    const float radius = regiment.formation.body_radius_m;
    const bool breach_lane = UsesTacticalBreachLane(world, transit);
    const bool two_files = !breach_lane && width >= 4.f * radius + .6f;
    const float gap = two_files ? radius + .16f : 0.f;
    FortressPassageFiles files{{FortressPassageFile{-gap}, FortressPassageFile{gap}}, two_files};
    if (!inspect_ground_bodies && !breach_lane && !UsesDaykanPassageFiles(world, transit))
        return files;

    const auto center = transit.entry + channel * .5f;
    const auto clear_length = length + (breach_lane ? PassageExitStep(radius) : 0.f);
    struct Body { float along, offset, clearance; };
    std::vector<Body> portal_bodies;
    const auto collect = [&](Vec3 position, float other_radius) {
        const auto relative = position - transit.entry;
        const float along = Dot(relative, axis);
        const float offset = Dot(relative, lateral);
        const float clearance = radius + other_radius + .02f;
        if (along + clearance >= 0.f && along - clearance <= clear_length &&
            std::abs(offset) <= width * .5f + clearance)
            portal_bodies.push_back({along, offset, clearance});
    };
    const auto measure = [&](const Body &body, FortressPassageFile &file) {
        const float side = body.offset - file.offset;
        const float clearance = body.clearance;
        if (std::abs(side) >= clearance)
            return;
        const float reach = std::sqrt(clearance * clearance - side * side);
        if (body.along + reach >= 0.f && body.along - reach <= clear_length)
            file.stop = std::min(file.stop, body.along - reach);
    };
    if (contact && !inspect_ground_bodies) {
        for (const auto &[position, other_radius] :
             contact->GroundBodiesNear(center, clear_length - length * .5f + width * .5f + radius, regiment.id))
            collect(position, other_radius);
    } else {
        // Order delivery has no per-tick contact index. Inspect each figure once
        // for the whole portal, independent of how many figures will transit it.
        for (const auto &unit : world.units) {
            if (!unit.alive || unit.regiment == regiment.id || std::abs(unit.pose.position.z - center.z) > 1.8f ||
                std::ranges::find(ignored, unit.id) != ignored.end() || IsInTimeCorridor(world, unit.regiment))
                continue;
            const auto *owner = FindRegiment(world, unit.regiment);
            const auto body_radius = contact ? contact->BodyRadius(unit) : owner ? owner->formation.body_radius_m : .25f;
            collect(unit.pose.position, body_radius);
        }
    }
    const auto check_file = [&](FortressPassageFile &file) {
        for (const auto &body : portal_bodies)
            measure(body, file);
        const auto shift = lateral * file.offset;
        const auto limit = FortressRamPassageLimit(world, {transit.entry + shift, 0.f},
                                                   {transit.exit + shift, 0.f}, {2.f * radius, 2.f * radius});
        if (limit < .999f)
            file.stop = std::min(file.stop, length * limit);
    };
    check_file(files.lanes[0]);
    if (files.two_files)
        check_file(files.lanes[1]);
    if (breach_lane)
        return files;
    if (files.Blocked()) {
        // Project discs that touch the channel onto offsets of straight files.
        // Then try the actual terrain sweep for the midpoint of each usable gap.
        const float jamb = std::max(0.f, width * .5f - radius - .08f);
        std::vector<std::pair<float, float>> occupied;
        for (const auto &body : portal_bodies) {
            const float distance = std::abs(body.along - std::clamp(body.along, 0.f, length));
            const float reach = std::sqrt(std::max(0.f, body.clearance * body.clearance - distance * distance));
            occupied.emplace_back(body.offset - reach, body.offset + reach);
        }
        std::ranges::sort(occupied);
        const auto open_file = [&](float from, float to) -> std::optional<FortressPassageFile> {
            if (to - from <= .02f)
                return {};
            const float offset = std::midpoint(from, to);
            const auto shift = lateral * offset;
            if (UnitTerrainLimit(world, transit.entry + shift, transit.exit + shift, radius) >= 1.f &&
                FortressRamPassageLimit(world, {transit.entry + shift, 0.f}, {transit.exit + shift, 0.f},
                                        {2.f * radius, 2.f * radius}) >= .999f)
                return FortressPassageFile{offset};
            return {};
        };
        float open_from = -jamb;
        for (const auto &[from, to] : occupied) {
            if (const auto alternate = open_file(open_from, std::min(from, jamb)))
                return {{*alternate, *alternate}, false};
            open_from = std::max(open_from, to);
        }
        if (const auto alternate = open_file(open_from, jamb))
            return {{*alternate, *alternate}, false};
    } else if (files.two_files && (std::isfinite(files.lanes[0].stop) || std::isfinite(files.lanes[1].stop))) {
        const auto available = files.lanes[std::isfinite(files.lanes[0].stop) ? 1 : 0];
        return {{available, available}, false};
    }
    return files;
}

bool IsDestroyedFortressGate(const World &world, uint32_t segment) {
    return segment && segment <= world.siege_segments.size() &&
        segment <= world.scenario.siege_segments.size() &&
        world.scenario.siege_segments[segment - 1].kind != SiegeSegmentKind::Wall &&
        !SiegeSegmentIntact(world, segment) && !IsCapturedFortressGate(world.siege_segments[segment - 1]);
}

bool IsGateJamImmobilized(const World &world, const GateJam &jam) {
    if (world.magic_effects.empty())
        return false;
    const auto *unit = FindUnit(world, jam.unit);
    return unit && (MagicMovementMultiplier(world, unit->regiment, unit->id) <= 0.f ||
                    (unit->regiment && MagicMovementMultiplier(world, unit->regiment) <= 0.f));
}

namespace {
constexpr Tick GateWatchInterval = 40;
constexpr Tick GateClearanceHold = 100;
constexpr float GateStallMovement = .18f;

bool CanMarkGateBlocker(const World &world, const UnitState &unit, const RegimentState *owner) {
    return unit.alive && unit.control == ControlMode::FormationControlled && unit.platform == BattlePlatform::None &&
        unit.troop != UnitTroop::Mounted && unit.monster_kind == MonsterKind::None &&
        !unit.jump_started_tick && !unit.fortress_descending && !unit.skirmisher && !unit.skirmisher_returning &&
        (!owner || (!owner->wall_detachment && !owner->flight_capable && !owner->panic &&
                    !owner->following_officer && (!owner->order || !owner->order->player_direct))) &&
        !IsInTimeCorridor(world, unit.regiment) &&
        !IsSiegeEquipmentCrew(world, unit.id) &&
        std::ranges::find(world.officers, unit.id, &OfficerSpec::unit) == world.officers.end();
}

bool GateBlockerCommitted(const World &world, const UnitState &unit) {
    return unit.kneeling_fire_tick || unit.melee_threat_until > world.tick ||
        std::ranges::any_of(world.attacks, [&](const PendingAttack &attack) {
            return !attack.projectile && (attack.source == unit.id || attack.target == unit.id);
        });
}

bool GateRecoverySweep(const World &world, const UnitState &unit, Vec3 from, Vec3 to, float radius,
                       const LocalMelee *contact) {
    if (const auto &field = world.scenario.field_bounds;
        field && (std::abs(to.x) + radius > field->half_width_m || std::abs(to.y) + radius > field->half_height_m))
        return false;
    const FormationFootprint footprint{2.f * radius, 2.f * radius};
    if (UnitTerrainLimit(world, from, to, radius) < 1.f ||
        FortressRamPassageLimit(world, {from, 0.f}, {to, 0.f}, footprint) < .999f ||
        FireWallMovementLimit(world, {from, 0.f}, {to, 0.f}, footprint) < 1.f)
        return false;
    const auto path = to - from;
    const auto square_length = Dot(path, path);
    const auto team = UnitTeam(world, unit);
    for (const auto &other : world.units) {
        const auto point = other.pose.position;
        if (!other.alive || other.id == unit.id || std::abs(point.z - from.z) > 1.8f ||
            IsInTimeCorridor(world, other.regiment))
            continue;
        const auto *owner = FindRegiment(world, other.regiment);
        const auto other_radius = contact ? contact->BodyRadius(other) : owner ? owner->formation.body_radius_m : .25f;
        const bool allied = UnitTeam(world, other) == team;
        const auto melee_reach = std::max(unit.archer ? DaggerWeapon(unit).range : unit.weapon.range,
                                          other.archer ? DaggerWeapon(other).range : other.weapon.range);
        const auto buffer = allied ? radius + other_radius + .04f : std::max(radius + other_radius + 1.6f, melee_reach);
        const Vec3 delta{point.x - from.x, point.y - from.y, 0.f};
        const auto projection = Dot(delta, path);
        const auto nearest = path * (square_length > 0.f ? std::clamp(projection / square_length, 0.f, 1.f) : 0.f);
        // A figure already touching a friendly body can step away from it.
        const bool separating = allied && projection < 0.f && Length(path - delta) >= buffer;
        if (Length(nearest - delta) < buffer && !separating)
            return false;
    }
    return true;
}

std::optional<Vec3> GateRecoveryDestination(const World &world, const GateJam &jam, const UnitState &unit,
                                            float radius, const LocalMelee *contact) {
    constexpr float MaxRecoveryTravel = 7.f;
    const auto from = unit.pose.position;
    const auto axis = (jam.exit - jam.entry) * (1.f / Distance(jam.entry, jam.exit));
    const auto lateral = Vec3{-axis.y, axis.x, 0.f};
    const auto center = (jam.exit + jam.entry) * .5f;
    const auto offset = Dot(from - center, lateral);
    const auto outside = .5f * FortressPassageWidth(world, {.segment = jam.segment}, lateral) + radius + .25f;
    const auto fits = [&](Vec3 to, Vec3 through) {
        return Distance(from, through) + Distance(through, to) <= MaxRecoveryTravel &&
            GateRecoverySweep(world, unit, from, through, radius, contact) &&
            GateRecoverySweep(world, unit, through, to, radius, contact);
    };
    for (const auto direction : {1.f, -1.f}) {
        auto mouth = (direction > 0.f ? jam.exit : jam.entry) + axis * (direction * (radius + .3f));
        mouth.z = from.z;
        const auto through = mouth + lateral * offset;
        for (const auto side : {offset < 0.f ? -1.f : 1.f, offset < 0.f ? 1.f : -1.f}) {
            const auto refuge = mouth + lateral * (side * outside);
            if (fits(refuge, through) || (Distance(from, refuge) <= MaxRecoveryTravel &&
                                         GateRecoverySweep(world, unit, from, refuge, radius, contact)))
                return refuge;
        }
        // A file that already belongs in the passage can finish on the far side.
        if (direction > 0.f && jam.waiting == unit.regiment && Distance(from, through) <= MaxRecoveryTravel &&
            GateRecoverySweep(world, unit, from, through, radius, contact))
            return through;
    }
    return {};
}
} // namespace

bool HoldClearedGateBlocker(const World &world, const UnitState &unit, const RegimentState &owner) {
    return !world.gate_jams.empty() && !owner.panic &&
        (!owner.order || !owner.order->player_direct) &&
        std::ranges::any_of(world.gate_jams, [&](const GateJam &jam) {
            return jam.unit == unit.id && jam.cleared_tick && world.tick + 1 - jam.cleared_tick < GateClearanceHold &&
                (jam.waiting != owner.id || Dot(unit.pose.position - jam.entry, jam.exit - jam.entry) < 0.f);
        }) && !GateBlockerCommitted(world, unit);
}

bool ObserveFortressGateJam(World &world, const RegimentState &regiment, const FortressTransit &transit,
                            std::optional<bool> existing_files_blocked) {
    if (!IsDestroyedFortressGate(world, transit.segment) || transit.entry.z != 0.f || transit.exit.z != 0.f ||
        !IsSiegeAttacker(world, regiment.team) || regiment.panic)
        return false;
    const auto channel = transit.exit - transit.entry;
    const auto length = Length(channel);
    if (length < .1f)
        return false;
    const auto axis = channel * (1.f / length);
    const auto lateral = Vec3{-axis.y, axis.x, 0.f};
    const auto half_width = FortressPassageWidth(world, transit, lateral) * .5f;
    if (!std::ranges::any_of(regiment.units, [&](UnitId id) {
            const auto &unit = *FindUnit(world, id);
            const auto delta = unit.pose.position - transit.entry;
            return unit.alive && unit.speed > 0.f && std::abs(delta.z) < .15f &&
                Dot(delta, axis) >= -8.f && Dot(delta, axis) <= length &&
                std::abs(Dot(delta, lateral)) <= half_width + 5.f;
        }))
        return false;

    const bool files_blocked = existing_files_blocked ? *existing_files_blocked
        : FindFortressPassageFiles(world, regiment, transit, nullptr, {}, true).Blocked();
    const auto tick = world.tick + 1;
    bool observed = false;
    for (const auto &unit : world.units) {
        const auto point = unit.pose.position;
        const auto delta = point - transit.entry;
        const auto depth = Dot(delta, axis);
        const auto offset = std::abs(Dot(delta, lateral));
        const bool own_file = unit.regiment == regiment.id;
        if (!unit.alive || std::abs(delta.z) >= .15f || depth < -1.5f || depth > length + 1.5f ||
            offset > half_width + 1.5f || (files_blocked ? own_file : !own_file) || UnitTeam(world, unit) != regiment.team)
            continue;
        const auto *owner = FindRegiment(world, unit.regiment);
        const float radius = owner ? owner->formation.body_radius_m : .25f;
        const float shoulder = radius + regiment.formation.body_radius_m;
        if (depth < -shoulder || depth > length + shoulder || offset > half_width + radius ||
            (!own_file && owner && owner->fortress_transit) || !CanMarkGateBlocker(world, unit, owner))
            continue;
        if (own_file) {
            if (depth < 0.f || depth > length)
                continue;
            // Transit slots can still point behind the jamb. Use the bodies in this file
            // to tell its stalled lead from figures that are simply waiting their turn.
            bool follower = false;
            bool preceding = false;
            for (const auto id : regiment.units) {
                const auto &member = *FindUnit(world, id);
                const auto distance = member.pose.position - point;
                const auto advance = Dot(distance, axis);
                if (!member.alive || std::abs(distance.z) >= .15f || std::abs(Dot(distance, lateral)) >= shoulder)
                    continue;
                follower |= advance < -.15f && advance >= -5.f && member.speed > 0.f &&
                    member.control == ControlMode::FormationControlled;
                preceding |= advance > .15f && depth + advance <= length;
            }
            if (!follower || preceding)
                continue;
        }
        const auto found = std::ranges::find_if(world.gate_jams, [&](const GateJam &jam) {
            return jam.segment == transit.segment && jam.unit == unit.id;
        });
        const GateJam observation{transit.segment, unit.id, regiment.id, transit.entry, transit.exit, point, tick, tick};
        observed |= found == world.gate_jams.end() || !found->cleared_tick;
        if (found == world.gate_jams.end())
            world.gate_jams.push_back(observation);
        else if (!found->cleared_tick && found->observed_tick != tick) {
            if (tick - found->observed_tick > GateWatchInterval || Distance(point, found->position) > GateStallMovement)
                *found = observation;
            else {
                found->observed_tick = tick;
                found->waiting = regiment.id;
                found->entry = transit.entry;
                found->exit = transit.exit;
            }
        }
    }
    return observed;
}

void AdvanceFortressGateWatch(World &world, const LocalMelee *contact) {
    if (world.gate_jams.empty() || world.tick % GateWatchInterval != 0)
        return;
    const auto tick = world.tick + 1;
    std::erase_if(world.gate_jams, [&](const GateJam &jam) {
        const auto *unit = FindUnit(world, jam.unit);
        return !unit || !unit->alive || !IsDestroyedFortressGate(world, jam.segment) ||
            (jam.cleared_tick ? tick - jam.cleared_tick >= GateClearanceHold
                              : tick - jam.observed_tick >= GateWatchInterval);
    });
    const auto eligible = [&](const GateJam &jam) {
        if (jam.cleared_tick || tick - jam.stalled_since < GateWatchInterval ||
            tick - jam.observed_tick > GateWatchInterval / 2)
            return false;
        const auto &unit = *FindUnit(world, jam.unit);
        const auto *owner = FindRegiment(world, unit.regiment);
        const auto *waiting = FindRegiment(world, jam.waiting);
        return Distance(unit.pose.position, jam.position) <= GateStallMovement && CanMarkGateBlocker(world, unit, owner) &&
            waiting && !waiting->panic && !waiting->units.empty();
    };
    std::vector<uint32_t> cleared;
    std::map<std::pair<uint32_t, RegimentId>, FortressPassageFiles> open_files;
    for (auto &jam : world.gate_jams) {
        if (!eligible(jam))
            continue;
        auto &unit = *FindUnit(world, jam.unit);
        const auto *owner = FindRegiment(world, unit.regiment);
        const auto radius = contact ? contact->BodyRadius(unit) : owner ? owner->formation.body_radius_m : .25f;
        if (jam.waiting != unit.regiment) {
            const auto &waiting = *FindRegiment(world, jam.waiting);
            const auto key = std::pair{jam.segment, jam.waiting};
            const FortressTransit transit{.segment = jam.segment, .entry = jam.entry, .exit = jam.exit};
            auto clear = open_files.find(key);
            if (clear == open_files.end()) {
                // Use the ordinary passage test to identify a lane that these stalled allies
                // are obstructing. Retain enemies, moving figures, terrain and equipment.
                std::vector<UnitId> blockers;
                for (const auto &other : world.gate_jams)
                    if (other.segment == jam.segment && other.waiting == jam.waiting && eligible(other))
                        blockers.push_back(other.unit);
                auto files = FindFortressPassageFiles(world, waiting, transit, contact, {}, true);
                if (files.Blocked())
                    files = FindFortressPassageFiles(world, waiting, transit, contact, blockers, true);
                else
                    for (auto &lane : files.lanes)
                        lane.stop = 0.f;
                clear = open_files.emplace(key, files).first;
            }
            const auto length = Distance(jam.entry, jam.exit);
            const auto axis = (jam.exit - jam.entry) * (1.f / length);
            const auto delta = unit.pose.position - jam.entry;
            const auto along = std::clamp(Dot(delta, axis), 0.f, length);
            const Vec3 lateral{-axis.y, axis.x, 0.f};
            if (std::ranges::none_of(clear->second.lanes, [&](const FortressPassageFile &lane) {
                    return !std::isfinite(lane.stop) &&
                        Length(delta - axis * along - lateral * lane.offset) < radius + waiting.formation.body_radius_m + .02f;
                }))
                continue;
        }
        if (!jam.marked_tick)
            jam.marked_tick = tick;
        // Other ranks can be fighting while this soldier is stuck. Use individual
        // combat state and the swept enemy clearance to guard the actual move.
        if (std::ranges::find(cleared, jam.segment) != cleared.end() || GateBlockerCommitted(world, unit) ||
            IsGateJamImmobilized(world, jam))
            continue;
        if (const auto destination = GateRecoveryDestination(world, jam, unit, radius, contact)) {
            unit.pose.position = *destination;
            unit.bypassing = false;
            unit.contact_travel = {};
            jam.cleared_tick = tick;
            cleared.push_back(jam.segment);
            if (unit.regiment == jam.waiting) {
                auto &active = *FindRegiment(world, jam.waiting);
                if (active.fortress_transit)
                    active.fortress_transit->progress_tick = world.tick;
            }
        }
    }
}

static void AdvanceFortressTransit(World &world, RegimentState &regiment, float dt, const LocalMelee *contact,
                                   std::span<const Obstacle> speed_terrain, bool immobilized) {
    auto &transit = *regiment.fortress_transit;
    const bool breach_lane = UsesTacticalBreachLane(world, transit);
    const auto *head = breach_lane ? BreachLaneOwner(world, regiment, transit) : nullptr;
    const bool reserved = breach_lane ? head != nullptr :
        std::ranges::any_of(world.regiments, [&](const RegimentState &ally) {
            return ally.team == regiment.team && !ally.units.empty() && ally.fortress_transit &&
                ally.fortress_transit->segment == transit.segment && ally.fortress_transit->order < transit.order;
        });
    const bool daykan_passage = UsesDaykanPassageFiles(world, transit);
    if (head) {
        if (!immobilized && BreachTransitStalled(world, *head->fortress_transit) &&
            !BreachTransitUnderway(world, regiment, transit))
            ReplanStalledBreach(world, regiment);
        return;
    }
    if (reserved && !daykan_passage) {
        if (!immobilized)
            transit.progress_tick = world.tick;
        return;
    }
    const auto channel = transit.exit - transit.entry;
    const float length = Length(channel);
    const auto axis = channel * (1.f / length);
    const auto lateral = Vec3{-axis.y, axis.x, 0.f};
    const float body_radius = regiment.formation.body_radius_m;
    const auto files = FindFortressPassageFiles(world, regiment, transit, contact);
    const float lane_gap = files.two_files ? files.lanes[1].offset : 0.f;
    const float holding_distance = std::max(2.f, body_radius * 4.f + .5f);
    const float headway = body_radius * 2.f + .35f;
    const auto lane_index = [&](float offset) { return lane_gap > 0.f && offset > 0.f ? 1u : 0u; };
    const auto lane_offset = [&](unsigned index) { return files.lanes[index].offset; };
    const bool inward_assault = IsInwardAssaultTransit(world, regiment);
    const bool finish_at_posts = daykan_passage && !inward_assault && regiment.order &&
        regiment.order->id == transit.order && regiment.order->priority != SiegeAssaultPriority;
    const bool outer_gate = world.scenario.siege_segments[transit.segment - 1].kind == SiegeSegmentKind::OuterGate;
    const bool close_files = inward_assault || outer_gate;
    const bool yield_to_ram = daykan_passage && outer_gate && axis.x > .99f &&
        std::ranges::any_of(world.siege_equipment, [](const auto &equipment) {
            return equipment.kind == SiegeEquipmentKind::Ram && equipment.phase == SiegeEquipmentPhase::Carrying;
        });
    const auto court = (axis.x > .99f || (axis.x < -.99f && FortressOuterGateSegment(world))) &&
        transit.segment == FortressGateSegment(world)
        ? ActivePalaepaphosCourt(*world.scenario.fortress, world.scenario.obstacles) : std::nullopt;
    const auto turns = court ? (axis.x > 0.f ? court->Passage() : court->ExitPassage()) : std::array<Vec3, 3>{};
    const bool passes_court = court && Dot(transit.destination.position - turns.back(), axis) >= 0.f;
    const bool two_gate_court = passes_court && FortressOuterGateSegment(world);
    if (!reserved && world.tick % GateWatchInterval == 0) {
        if (two_gate_court) {
            // The order owns the inner gate but its approach begins at the outer
            // door. Both turns lead to gates with the same direction of travel.
            for (const auto gate : {FortressOuterGateSegment(world), FortressGateSegment(world)}) {
                const auto &bounds = world.scenario.siege_segments[gate - 1].bounds;
                auto center = SiegeSegmentAimPoint(world, gate);
                center.z = 0.f;
                const auto half = (std::abs(axis.x) * (bounds.max_x - bounds.min_x) +
                                   std::abs(axis.y) * (bounds.max_y - bounds.min_y)) * .5f + body_radius + .15f;
                ObserveFortressGateJam(world, regiment,
                    {.segment = gate, .entry = center - axis * half, .exit = center + axis * half},
                    immobilized ? std::optional{false} : std::nullopt);
            }
        } else {
            ObserveFortressGateJam(world, regiment, transit,
                immobilized || daykan_passage ? std::optional{!immobilized && files.Blocked()} : std::nullopt);
        }
    }
    if (immobilized)
        return;
    // Keep an uncontested file together longer. Under fire the men clear the masonry
    // and can turn into the courtyard before they run into the reserve's front rank.
    const bool release_at_outlet = two_gate_court && inward_assault &&
        std::ranges::any_of(world.units, [&](const UnitState &unit) {
            return unit.alive && UnitTeam(world, unit) != regiment.team &&
                std::abs(unit.pose.position.z - turns.back().z) < .25f &&
                Dot(unit.pose.position - turns.back(), axis) >= 0.f && Distance(unit.pose.position, turns.back()) <= 8.f;
        });
    std::array<UnitId, 2> next_in_file{};
    std::array<bool, 2> entry_occupied{};
    std::array<float, 2> approach_distance{std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    const auto eligible = [&](const UnitState &unit) {
        return unit.alive && unit.control != ControlMode::PlayerControlled &&
            !IsFortressAssaultTrooper(world, unit) && !IsSiegeEquipmentCrew(world, unit.id);
    };
    std::vector<unsigned> assignments;
    if (daykan_passage && files.two_files) {
        constexpr unsigned Unassigned = 2;
        assignments.resize(regiment.units.size(), Unassigned);
        std::array<size_t, 2> queued{};
        for (size_t i = 0; i < regiment.units.size(); ++i) {
            const auto &unit = *FindUnit(world, regiment.units[i]);
            if (!eligible(unit))
                continue;
            const auto from = unit.pose.position - transit.entry;
            const auto slot = unit.slot.position - transit.entry;
            const float along = Dot(from, axis);
            const float slot_along = Dot(slot, axis);
            const float slot_offset = Dot(slot, lateral);
            if (along >= -.025f) {
                // A figure in the passage already has a physical lane.
                assignments[i] = lane_index(Dot(from, lateral));
            } else if (std::abs(std::abs(slot_offset) - lane_gap) < .02f &&
                       (std::abs(slot_along + holding_distance) < .02f || std::abs(slot_along) < .02f)) {
                // Keep the lane that the figure has already approached.
                assignments[i] = lane_index(slot_offset);
            }
            if (assignments[i] != Unassigned && along < length)
                ++queued[assignments[i]];
        }
        for (size_t i = 0; i < regiment.units.size(); ++i) {
            const auto &unit = *FindUnit(world, regiment.units[i]);
            if (!eligible(unit) || assignments[i] != Unassigned)
                continue;
            const auto index = queued[0] == queued[1] ? lane_index(Dot(unit.pose.position - transit.entry, lateral))
                                                       : unsigned(queued[1] < queued[0]);
            assignments[i] = index;
            ++queued[index];
        }
    }
    const auto lane_for = [&](const UnitState &unit, float offset, size_t i) {
        if (!assignments.empty())
            return assignments[i];
        return court && lane_gap > 0.f ? unsigned(unit.slot_index % 2) : lane_index(offset);
    };

    // Let each waiting rank move to the approach line, then admit the closest
    // figure on either file only after the preceding figure has made room.
    for (size_t i = 0; i < regiment.units.size(); ++i) {
        const auto id = regiment.units[i];
        const auto &unit = *FindUnit(world, id);
        if (!eligible(unit) || HoldClearedGateBlocker(world, unit, regiment))
            continue;
        const auto from = unit.pose.position - transit.entry;
        const float along = Dot(from, axis);
        const float offset = Dot(from, lateral);
        const auto index = lane_for(unit, offset, i);
        if (along >= -.025f && along < headway && std::abs(offset - lane_offset(index)) < headway)
            entry_occupied[index] = true;
        if (along < -.025f || (along < headway && std::abs(offset - lane_offset(index)) >= .07f)) {
            const float distance = std::hypot(along, offset - lane_offset(index));
            const auto entrance = transit.entry + lateral * lane_offset(index);
            if (distance < approach_distance[index] &&
                (!close_files || UnitTerrainLimit(world, unit.pose.position, entrance, body_radius) >= 1.f)) {
                approach_distance[index] = distance;
                next_in_file[index] = id;
            }
        }
    }
    const float pace = PaceMultiplier(world, regiment);
    const float fatigue = 1.f - .35f * regiment.fatigue;
    const auto posts = BuildFormationSlots(regiment.formation, transit.destination, uint32_t(regiment.slots.size()));
    std::vector<UnitId> courtyard_files;
    // Keep the files straight past the jamb. Give them room to fan out without
    // either head immediately cutting across the other at the end of the tunnel.
    constexpr float AssaultClearance = 5.5f;
    float post_clearance = std::numeric_limits<float>::max();
    for (const auto post : posts)
        post_clearance = std::min(post_clearance, std::max(0.f, Dot(post.position - transit.exit, axis) - .1f));
    // When the courtyard has depth for it, keep that first engagement clear of
    // the tunnel mouth. In shallow courtyards, fan out before the rear posts.
    // The exterior transit already extends past the full gatehouse. Release files at its mouth
    // so a compressed rear rank in the street cannot be held indefinitely at a second line.
    const float clear_run = breach_lane ? std::min(post_clearance, PassageExitStep(body_radius)) :
        outer_gate ? 0.f : inward_assault && post_clearance >= AssaultClearance
        ? AssaultClearance : std::min(post_clearance, std::max(2.f, 4.f * body_radius));
    float remaining = 0.f;
    bool cleared = true;
    for (size_t i = 0; i < regiment.units.size(); ++i) {
        const auto id = regiment.units[i];
        auto &unit = *FindUnit(world, id);
        if (!eligible(unit) || unit.slot_index >= posts.size())
            continue;
        if (HoldClearedGateBlocker(world, unit, regiment)) {
            remaining += Distance(unit.pose.position, transit.entry) + length +
                Distance(transit.exit, posts[unit.slot_index].position);
            cleared = false;
            continue;
        }
        const auto radius = contact ? contact->BodyRadius(unit) : body_radius;
        const auto from = unit.pose.position;
        const auto offset = Dot(from - transit.entry, lateral);
        // Two lanes only when both bodies and the jamb clearance fit. Once in the
        // passage, keep to the same lane until the whole body clears the exit.
        const auto index = lane_for(unit, offset, i);
        const auto lane = lateral * lane_offset(index);
        const float along = Dot(from - transit.entry, axis);
        const auto entry = transit.entry + lane;
        const auto mouth = transit.exit + lane;
        const auto clear_point = mouth + axis * clear_run;
        const auto exit = UnitTerrainLimit(world, mouth, clear_point, radius) >= 1.f ? clear_point : mouth;
        const Vec3 rear = passes_court ? turns.back() : exit;
        const float spread_run = passes_court && !release_at_outlet
            ? std::clamp(Dot(transit.destination.position - rear, axis), 0.f, 4.f) : 0.f;
        float court_lane = lane_offset(index);
        // Keep the file selected at the jamb while the middle leg runs sideways.
        if (passes_court && Dot(from - mouth, axis) >= -.025f) {
            const auto prior = unit.slot.position;
            if (std::abs(std::abs(prior.x - court->center.x) - lane_gap) < .02f)
                court_lane = Dot(prior - court->center, axis) > 0.f ? -lane_gap : lane_gap;
            else if (Dot(prior - rear, axis) >= -.02f)
                court_lane = Dot(prior - rear, lateral) < 0.f ? -lane_gap : lane_gap;
        }
        const auto bend = (lateral - axis) * court_lane;
        const auto outlet = passes_court ? rear + axis * spread_run + lateral * (court_lane * (1.f + spread_run)) : exit;
        std::array<Vec3, 4> stops{};
        if (passes_court)
            stops = {turns[0] + bend, turns[1] + bend, rear + lateral * court_lane, outlet};
        size_t leg = 0;
        // A post is assigned beyond the jamb only after the file physically crosses.
        // Keep letting these soldiers fight if they turn back along the inside wall for a ladder.
        const bool already_inside = inward_assault && !unit.archer && unit.slot == posts[unit.slot_index];
        // The last waypoint adds a metre beyond the masonry for an orderly march.
        // Assault files can start to fan out once their backs have cleared the wall.
        const float spare_run = release_at_outlet ? std::max(0.f, court->scale - radius - .05f) : 0.f;
        const bool crossed = already_inside || Dot(from - outlet, axis) >= -.025f - spare_run;
        const bool in_file = along >= -.025f && std::abs(offset - lane_offset(index)) < .07f;
        if (crossed && unit.slot != posts[unit.slot_index]) {
            // Fill the foremost posts first. A parked rear rank would obstruct
            // all later arrivals assigned to ranks farther from the doorway.
            UnitState *available = &unit;
            auto preference = [&](const UnitState &figure) {
                const auto post = posts[figure.slot_index].position - exit;
                return std::pair{Dot(post, axis), -std::abs(Dot(post, lateral))};
            };
            for (const auto member : regiment.units) {
                auto &other = *FindUnit(world, member);
                if (eligible(other) && other.slot_index < posts.size() && other.slot != posts[other.slot_index] &&
                    preference(other) > preference(*available))
                    available = &other;
            }
            std::swap(unit.slot_index, available->slot_index);
        }
        const auto station = posts[unit.slot_index].position;
        if (inward_assault && crossed && !unit.archer) {
            unit.slot = posts[unit.slot_index];
            courtyard_files.push_back(id);
            continue;
        }
        auto target = station;
        if (!crossed) {
            if (passes_court && Dot(from - mouth, axis) >= -.025f) {
                // A waiting neighbour can prevent a figure reaching an exact point.
                // Advance when its body is in the turning area and the next leg is clear.
                for (size_t i = 1; i < stops.size(); ++i)
                    if (Distance(unit.slot.position, stops[i]) < .02f)
                        leg = i;
                if (release_at_outlet) {
                    if (leg < 2 && Dot(from - turns[1], axis) > radius &&
                        UnitTerrainLimit(world, from, stops[2], radius) >= 1.f)
                        leg = 2;
                    else if (leg == 0 && Dot(from - turns[0], lateral) > radius &&
                        UnitTerrainLimit(world, from, stops[1], radius) >= 1.f)
                        leg = 1;
                }
                while (leg + 1 < stops.size() &&
                       (Distance(from, stops[leg]) <= radius * 2.f + .18f ||
                        Dot(from - stops[leg], leg == 1 ? lateral : axis) >= 0.f) &&
                       UnitTerrainLimit(world, from, stops[leg + 1], radius) >= 1.f)
                    ++leg;
                target = stops[leg];
            } else if (in_file || along >= headway)
                target = passes_court ? mouth : exit;
            else if (next_in_file[index] == id && (!entry_occupied[index] || along >= -.025f))
                target = UnitTerrainLimit(world, from, entry, radius) >= 1.f ? entry :
                    transit.entry - axis * .1f + lateral * offset;
            else if (close_files) {
                // Close up behind the lead file while it is in the passage.
                target = entry - axis * holding_distance;
                if (UnitTerrainLimit(world, from, target, radius) < 1.f) {
                    // An earthwork can block the diagonal while leaving the
                    // lateral approach and middle of the gate road open.
                    const auto lined_up = from + lateral * Dot(target - from, lateral);
                    if (UnitTerrainLimit(world, from, lined_up, radius) >= 1.f &&
                        UnitTerrainLimit(world, lined_up, target, radius) >= 1.f)
                        target = lined_up;
                }
            } else
                target = from + axis * std::max(0.f, -holding_distance - along);
            // Treat a file obstruction as a point to approach and wait at. Keep
            // the absolute destination and do not assign a far-side post early.
            const float stop = reserved && along < 0.f ? -holding_distance : files.lanes[index].stop;
            const float advance = Dot(target - transit.entry, axis) - std::max(along, stop);
            if (advance > 0.f)
                target = target - axis * advance;
        }
        if (passes_court && !crossed) {
            remaining += Distance(outlet, station);
            if (Dot(from - mouth, axis) < -.025f)
                remaining += Distance(from, mouth) + Distance(mouth, stops[0]);
            else
                remaining += Distance(from, stops[leg]);
            for (size_t i = leg + 1; i < stops.size(); ++i)
                remaining += Distance(stops[i - 1], stops[i]);
        } else
            remaining += crossed ? Distance(from, station) : Distance(exit, station) +
            (in_file ? Distance(from, exit) : length + Distance(from, entry));
        // An ordinary move finishes at its assigned posts. Assault ingress can
        // release its files as soon as they leave the gate, to form under fire.
        cleared = cleared && crossed && (!finish_at_posts || Distance(from, station) <= .15f);
        unit.slot = {target, transit.destination.yaw};
        // Keep the queued file assignment, but do not step back under the reserve ram
        // immediately after its crew has made the infantry yield at the west gate.
        if (yield_to_ram && !crossed)
            target = FortressRamClearanceGoal(world, regiment, unit, target);
        if (contact && contact->HoldForWindup(unit))
            continue;
        const float speed = RankRefillSpeed(unit, pace, fatigue, regiment.disordered,
                                            1.f - .35f * regiment.artillery_pressure);
        auto destination = Towards(from, target, speed * dt);
        if (world.scenario.hill)
            destination = from + (destination - from) * HillUphillSpeedMultiplier(
                *world.scenario.hill, from, destination, unit.troop, speed);
        destination = Towards(from, target, Distance(from, destination) *
            TerrainSpeedMultiplier(from, destination, speed_terrain, unit.troop, speed));
        destination = from + (destination - from) * UnitTerrainLimit(world, from, destination, radius);
        if (contact) {
            // Keep the two files on their own bends through the gate court. An allied
            // bypass here can step across the other file and send both back toward the jamb.
            const bool inside_tunnel = (in_file && along < length) ||
                (breach_lane && along >= -.025f && !crossed) ||
                (passes_court && !crossed && Dot(from - mouth, axis) >= -.025f);
            unit.pose.position = contact->Constrain(unit, destination, inside_tunnel ? 0.f : speed, dt);
        } else {
            const FormationFootprint body{2.f * radius, 2.f * radius};
            const float clear = FormationMotionLimit(world, regiment, {from, 0.f},
                                                      {destination, 0.f}, body);
            unit.pose.position = from + (destination - from) * clear;
        }
        const auto travel = unit.pose.position - from;
        if (Length(travel) > .001f)
            unit.pose.yaw = std::atan2(travel.y, travel.x);
    }
    AdvanceIncomingCourtyardFiles(world, regiment, courtyard_files, dt, contact);
    if (cleared) {
        regiment.pose = transit.destination;
        regiment.slots = BuildFormationSlots(regiment.formation, regiment.pose, uint32_t(regiment.units.size()));
        FaceMagicRingSlots(world, regiment);
        auto members = RankMembers(world, regiment);
        MatchNearestSlots(regiment.slots, members);
        PrioritizeRanks(world, regiment, members);
        for (size_t i = 0; i < members.size(); ++i) {
            members[i]->slot_index = uint32_t(i);
            if (!HasReservedGateGuardPost(world, *members[i]))
                members[i]->slot = regiment.slots[i];
        }
        regiment.fortress_transit.reset();
        regiment.decision_tick = 0;
        return;
    }
    if (!breach_lane && (reserved || files.Blocked()))
        transit.progress_tick = world.tick;
    if (remaining < transit.best_remaining_m - .1f) {
        transit.best_remaining_m = remaining;
        transit.progress_tick = world.tick;
    } else if (breach_lane) {
        if (BreachTransitStalled(world, transit) && !BreachTransitUnderway(world, regiment, transit))
            ReplanStalledBreach(world, regiment);
    } else if (world.tick - transit.progress_tick >= 200) {
        regiment.order->status = OrderStatus::Failed;
        regiment.fortress_transit.reset();
        regiment.decision_tick = 0;
    }
}

namespace {
struct RegimentMovementPreparation {
    struct Figure {
        size_t index;
        bool equipment_crew;
    };
    std::vector<Figure> figures;
    std::vector<Obstacle> blocking_terrain;
    float min_x{}, min_y{}, max_x{}, max_y{};
    bool available{};

    bool ContainsSweep(Vec3 from, Vec3 to, float radius) const {
        return std::min(from.x, to.x) - radius >= min_x &&
               std::min(from.y, to.y) - radius >= min_y &&
               std::max(from.x, to.x) + radius <= max_x &&
               std::max(from.y, to.y) + radius <= max_y;
    }

    bool OnLevelCastleTownGround(const TerrainHill &hill) const {
        return InCastleTownLevelBounds(hill, min_x, min_y, max_x, max_y);
    }
};

bool AtUnchangedPost(const UnitState &unit, std::span<const Pose> slots, float refill_speed) {
    if (!unit.alive)
        return true;
    if (unit.control != ControlMode::FormationControlled || unit.skirmisher || unit.skirmisher_returning ||
        unit.slot_index >= slots.size() || !std::isfinite(refill_speed) ||
        (refill_speed != 0.f && refill_speed < std::numeric_limits<float>::min()))
        return false;
    const auto &post = slots[unit.slot_index];
    return unit.pose == post && unit.slot == post && !HasNegativeZero(post.position) &&
        !HasNegativeZero(unit.pose.position) && !HasNegativeZero(unit.slot.position) &&
        std::bit_cast<uint32_t>(unit.pose.yaw) == std::bit_cast<uint32_t>(post.yaw) &&
        std::bit_cast<uint32_t>(unit.slot.yaw) == std::bit_cast<uint32_t>(post.yaw);
}

RegimentMovementPreparation PrepareRegimentMovement(const World &w, const RegimentState &r,
                                                     std::span<const uint8_t> crew) {
    RegimentMovementPreparation result;
    result.available = true;
    result.figures.reserve(r.units.size());
    result.min_x = result.max_x = r.pose.position.x;
    result.min_y = result.max_y = r.pose.position.y;
    const auto *next = w.units.data();
    const auto *end = next + w.units.size();
    for (const auto id : r.units) {
        const auto *unit = next != end && next->id == id ? next : FindUnit(w, id);
        if (!unit)
            continue;
        next = unit + 1;
        if (!unit->alive)
            continue;
        const size_t index = unit - w.units.data();
        result.figures.push_back({index, !crew.empty() && crew[index]});
        const auto p = unit->pose.position;
        result.min_x = std::min(result.min_x, p.x);
        result.min_y = std::min(result.min_y, p.y);
        result.max_x = std::max(result.max_x, p.x);
        result.max_y = std::max(result.max_y, p.y);
    }
    // Include a normal rank step and body clearance. Larger steps and changes
    // made by earlier regiments fall back to the full terrain sweep.
    constexpr float Margin = 2.f;
    result.min_x -= Margin;
    result.min_y -= Margin;
    result.max_x += Margin;
    result.max_y += Margin;
    for (const auto &box : w.scenario.obstacles)
        if (TerrainBlocksMovement(box) &&
            !(result.max_x <= box.min_x || result.min_x >= box.max_x ||
              result.max_y <= box.min_y || result.min_y >= box.max_y))
            result.blocking_terrain.push_back(box);
    return result;
}

std::vector<RegimentMovementPreparation> PrepareMovement(const World &w, RegimentId controlled_circle,
                                                         RegimentId controlled_dragon,
                                                         const std::vector<bool> &courtyard_files) {
    constexpr size_t MinUnits = 1536;
    constexpr size_t MinRegimentsPerWorker = 6;
    const size_t count = w.regiments.size();
    const auto workers = std::min({size_t(4), size_t(std::thread::hardware_concurrency()),
                                   count / MinRegimentsPerWorker});
    if (w.units.size() < MinUnits || workers < 2)
        return {};
    std::vector<uint8_t> crew;
    if (!w.siege_equipment.empty() || !w.siege_mantlets.empty() || !w.siege_towers.empty()) {
        crew.resize(w.units.size());
        const auto mark = [&](UnitId id) {
            if (id)
                if (const auto *unit = FindUnit(w, id))
                    crew[unit - w.units.data()] = 1;
        };
        for (const auto &equipment : w.siege_equipment)
            for (const auto id : equipment.crew)
                mark(id);
        for (const auto &mantlet : w.siege_mantlets)
            for (const auto id : mantlet.pushers)
                mark(id);
        for (const auto &tower : w.siege_towers) {
            for (const auto id : tower.passengers)
                mark(id);
            for (const auto &boarder : tower.boarders)
                mark(boarder.unit);
        }
    }
    std::vector<RegimentMovementPreparation> prepared(count);
    const auto work = [&](size_t worker) {
        for (size_t i = worker; i < count; i += workers) {
            const auto &r = w.regiments[i];
            if (!r.wall_detachment && !r.fortress_transit && !r.units.empty() &&
                r.id != controlled_circle && r.id != controlled_dragon &&
                (courtyard_files.empty() || !courtyard_files[i]))
                prepared[i] = PrepareRegimentMovement(w, r, crew);
        }
    };
#ifdef _MSC_VER
    // Let the MSVC execution policy reuse its system thread-pool workers.
    constexpr std::array<size_t, 4> lanes{0, 1, 2, 3};
    std::for_each(std::execution::par, lanes.begin(), lanes.begin() + workers, work);
#else
    {
        std::array<std::jthread, 3> children;
        for (size_t worker = 1; worker < workers; ++worker)
            children[worker - 1] = std::jthread(work, worker);
        work(0);
    }
#endif
    return prepared;
}
} // namespace

void AdvanceFormations(World &w, float dt) {
    CompleteDeployments(w);
    std::optional<LocalMelee> contact;
    if (w.scenario.rules.local_melee) {
        UpdateSkirmishers(w);
        contact.emplace(w, dt);
    }
    AdvanceFormations(w, dt, contact ? &*contact : nullptr);
    if (contact) {
        contact->ApplyShoves(w);
        AdvanceFortressGateWatch(w, &*contact);
        contact->Refresh(w);
    } else
        AdvanceFortressGateWatch(w, nullptr);
}
namespace {
void UpdateCorridorFormation(World &world, RegimentState &r) {
    if (!r.march_corridor)
        return;

    const auto gathered = [&] {
        return std::ranges::all_of(r.units, [&](UnitId id) {
            const auto &unit = *FindUnit(world, id);
            return !unit.alive || unit.control == ControlMode::PlayerControlled || unit.skirmisher ||
                   unit.skirmisher_returning || IsAtFormationPost(r, unit);
        });
    };
    if (r.march_corridor->forming) {
        if (!gathered())
            return;
        if (r.formation.columns == r.march_corridor->deploy_columns) {
            r.march_corridor.reset();
            return;
        }
        r.march_corridor->forming = false;
    }

    if (r.march_lane || r.melee_engaged || r.panic || r.disordered ||
        (r.order && r.order->status == OrderStatus::Active && r.order->move_columns) ||
        (r.waypoint < r.route.size() && world.tick % 10 != r.id.value % 10))
        return;

    const auto columns = r.march_corridor->deploy_columns;
    auto deployment = r;
    deployment.formation.columns = columns;
    if (!CanRefileMarchHere(world, r, deployment.formation) || !gathered())
        return;
    // Deploy only after the remaining waypoints also fit the wide layout.
    for (size_t i = r.waypoint; i < r.route.size(); ++i) {
        const auto to = r.route[i];
        if (!CanContinueFormationMarch(world, deployment, to) ||
            !FormationRouteSegmentClear(world, deployment, to))
            return;
        deployment.pose = to;
    }
    if (ReformRegiment(world, r.id, deployment.formation) == Status::Ok) {
        r.march_corridor = MarchCorridor{columns, true};
        world.events.push_back({{world.next_event_id++}, world.tick + 1, EventKind::FormationReformed,
            {}, {}, r.id, 0.f, "deploying ranks beyond the narrow march corridor"});
    }
}
} // namespace

void AdvanceFormations(World &w, float dt, const LocalMelee *contact) {
    const auto controlled_circle = ControlledMagicCircleRegiment(w);
    const auto *controlled = FindUnit(w, w.controlled);
    const auto controlled_dragon = controlled && controlled->dragon_body_wound_limit ? controlled->regiment : RegimentId{};
    for (auto &regiment : w.regiments) {
        if (!regiment.flight_capable)
            continue;
        const auto level = [&](Vec3 &position) { position.z = regiment.pose.position.z; };
        for (auto &waypoint : regiment.route)
            level(waypoint.position);
        if (regiment.retreat_waypoint)
            level(*regiment.retreat_waypoint);
        if (regiment.march_lane) {
            level(regiment.march_lane->waypoint.position);
            level(regiment.march_lane->goal.position);
            for (auto &point : regiment.march_lane->detour)
                level(point);
        }
    }
    const auto courtyard_files = AdvanceCourtyardAssault(w, dt, contact);
    const auto approaching = ApproachingRank(w);
    const auto escort_assignments = RegimentEscorts(w, approaching.regiment);
    // Select the speed surfaces once for all ranks stepping in this pass.
    std::vector<Obstacle> speed_terrain;
    std::ranges::copy_if(w.scenario.obstacles, std::back_inserter(speed_terrain), TerrainAffectsMovementSpeed);
    std::vector<size_t> order(w.regiments.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        auto &x = w.regiments[a];
        auto &y = w.regiments[b];
        int xp = x.order ? x.order->priority : 0, yp = y.order ? y.order->priority : 0;
        return xp != yp ? xp > yp : x.id < y.id;
    });
    const bool regiment_tactics = w.scenario.rules.regiment_tactics;
    std::vector<std::optional<Pose>> shared_step(w.regiments.size());
    for (const auto &plan : ActiveFormationTranslations(w)) {
        for (const auto id : plan.members) {
            auto &r = *FindRegiment(w, id);
            shared_step[&r - w.regiments.data()] = r.pose;
        }
        const bool ready = std::ranges::all_of(plan.members, [&](RegimentId id) {
            const auto &r = *FindRegiment(w, id);
            return id != controlled_circle && id != controlled_dragon && r.ai_action == OrderType::MoveTo && r.waypoint < r.route.size() &&
                   (!contact || !contact->Engaged(r)) &&
                   !IsRecoveringFromMelee(w, r) &&
                   (!regiment_tactics || !r.separate_since || r.pursuit_target);
        });
        if (!ready)
            continue;
        const auto &lead = *FindRegiment(w, plan.members.front());
        const auto delta = lead.route[lead.waypoint].position - lead.pose.position;
        if (!CanTranslateFormationGroup(w, plan.members, delta)) {
            for (const auto id : plan.members) {
                auto &r = *FindRegiment(w, id);
                r.route.clear();
                r.waypoint = 0;
                r.decision_tick = w.tick + 5;
            }
            continue;
        }
        const float distance = Length(delta);
        float advance = distance;
        for (const auto id : plan.members) {
            const auto &r = *FindRegiment(w, id);
            const auto troop = FindUnit(w, r.units.front())->troop;
            const float speed = FormationTravelSpeed(w, r);
            const auto end = Towards(r.pose.position, r.route[r.waypoint].position, speed * dt);
            const bool high_flight = r.flight_capable && r.pose.position.z >= 5.f;
            const float hill = w.scenario.hill && !high_flight
                ? HillUphillSpeedMultiplier(*w.scenario.hill, r.pose.position, end, troop, speed) : 1.f;
            const float terrain = high_flight ? 1.f :
                TerrainSpeedMultiplier(r.pose.position, end, speed_terrain, troop, speed);
            advance = std::min(advance, speed * hill * terrain * dt);
        }
        const auto step = distance > 0.f ? delta * (advance / distance) : Vec3{};
        for (const auto id : plan.members) {
            auto &r = *FindRegiment(w, id);
            if (advance >= distance)
                r.pose.position = r.route[r.waypoint++].position;
            else
                r.pose.position = r.pose.position + step;
        }
    }
    const auto movement_preparation = PrepareMovement(w, controlled_circle, controlled_dragon, courtyard_files);
    std::vector<uint8_t> melee_windup;
    if (contact && !movement_preparation.empty() && !w.attacks.empty()) {
        melee_windup.resize(w.regiments.size());
        for (const auto &attack : w.attacks) {
            if (attack.projectile)
                continue;
            if (const auto *source = FindUnit(w, attack.source))
                if (const auto *owner = FindRegiment(w, source->regiment))
                    melee_windup[owner - w.regiments.data()] = 1;
        }
    }
    for (size_t index : order) {
        auto &r = w.regiments[index];
        if (r.id == controlled_circle || r.id == controlled_dragon || r.wall_detachment || r.units.empty() ||
            AttachedInfantry(r) ||
            (!courtyard_files.empty() && courtyard_files[index]))
            continue;
        const bool high_flight = r.flight_capable && r.pose.position.z >= 5.f;
        const float climb = r.flight_capable && r.pose.position.z != FlightHeight(r.flight_altitude) ? .55f : 1.f;
        const float mobility = MagicMovementMultiplier(w, r.id) * climb;
        if (mobility == 0.f && (!r.fortress_transit || w.tick % GateWatchInterval != 0))
            continue;
        if (r.fortress_transit) {
            AdvanceFortressTransit(w, r, dt * mobility, contact, speed_terrain, mobility == 0.f);
            continue;
        }
        UpdateCorridorFormation(w, r);
        const bool refiling_corridor = r.march_corridor && r.march_corridor->forming;
        const bool deploying = IsDeploying(w, r);
        const bool disordered = regiment_tactics && r.disordered;
        const auto &lead = *FindUnit(w, r.units.front());
        const auto previous_waypoint = r.waypoint;
        const auto troop = lead.troop;
        const float fatigue_factor = regiment_tactics ? 1.f - .35f * r.fatigue : 1.f;
        const Pose previous = shared_step[index].value_or(r.pose);
        const auto presence = AllowsPresenceMarch(r, r.ai_action) ? GetOfficerPresence(w, r.id) : OfficerPresence{};
        const float march_scale = SynchronizedMarch(r) ? 1.f : 1.f + presence.MarchSpeed();
        const bool voice_close = HasOfficerOrder(w, r, OfficerOrderAction::CloseRanks);
        const float reform_scale = 1.f + presence.RankRefill() + (voice_close ? .35f : 0.f);
        const auto escape = !shared_step[index] ? LooseSkirmishEscape(w, r, troop, dt * mobility) : Vec3{};
        if (regiment_tactics && r.panic && r.individual_routing) {
            r.march_launch_age = 0.f;
            AdvanceIndividualRout(w, r, dt * mobility, contact);
            continue;
        }
        const bool evading = escape != Vec3{};
        const bool ordered_retreat = IsWithdrawing(r.ai_action);
        const bool withdrawing = ordered_retreat || evading;
        const bool chariot = regiment_tactics && lead.platform == BattlePlatform::ScythedChariot;
        const bool driving_past = chariot && IsAttacking(r.ai_action) && r.waypoint < r.route.size();
        const bool closing_gap = !chariot && !deploying && !refiling_corridor && contact && !r.panic && !withdrawing &&
            !contact->Engaged(r) && !r.following_officer && !r.march_lane && r.waypoint >= r.route.size() &&
            !IsRecoveringFromMelee(w, r) && contact->CanCloseAssaultGap(r);
        // Long defensive weapons can register contact before a charging wedge can strike.
        // Keep its formation moving until a forward rider has a target within reach.
        const bool wedge_still_approaching = !deploying && !withdrawing && contact &&
            r.formation.shape == FormationShape::Wedge && r.cavalry_phase == CavalryPhase::Approach &&
            r.charge_runup_m >= HorseCavalryTuning(lead).charge_runup_m && IsHorseCavalry(lead) &&
            contact->Engaged(r) && r.waypoint < r.route.size() &&
            std::abs(Angle(r.route[r.waypoint].yaw - r.pose.yaw)) < .01f &&
            Dot(r.route[r.waypoint].position - r.pose.position, Forward(r.pose.yaw)) > .05f &&
            ClearMarchStep(w, r, r.pose, {r.pose.position + Forward(r.pose.yaw) * .05f, r.pose.yaw},
                           troop, Footprint(r)) &&
            std::ranges::none_of(r.units, [&](UnitId id) {
                const auto &rider = *FindUnit(w, id);
                return rider.control == ControlMode::FormationControlled && IsFormationFrontRank(r, rider) &&
                       contact->StrikeTarget(rider, r.team);
            });
        const bool locked = !driving_past && !wedge_still_approaching && !deploying && contact &&
            (contact->Engaged(r) || closing_gap) && !r.panic && !withdrawing;
        std::span<const RegimentEscort> escorts;
        if (!escort_assignments.empty() && !deploying && !withdrawing && !r.panic) {
            const auto assigned = std::ranges::equal_range(escort_assignments, r.id, {},
                [](const auto &escort) { return escort.member->regiment; });
            escorts = {assigned.begin(), assigned.end()};
        }
        if (locked)
            contact->AdvanceLine(w, r, dt * mobility, escorts, closing_gap);
        const bool contact_just_ended = r.separate_since && r.separate_since == w.tick &&
                                       !r.panic && !withdrawing;
        // Tactical casualties leave unoccupied slots until the formation actually reforms.
        const bool close_legacy_ranks = !regiment_tactics && r.slots.size() != r.units.size();
        if (contact && !locked && (close_legacy_ranks || contact_just_ended))
            CloseCasualtyGaps(w, r);
        if (((r.ranged_gap_since && w.scenario.rules.close_ranged_casualty_gaps) ||
             (voice_close && r.slots.size() != r.units.size())) &&
            !r.panic && !deploying && !withdrawing && !r.melee_engaged &&
            (!contact || !contact->Engaged(r)) && !IsRecoveringFromMelee(w, r)) {
            // Give survivors a moment to react and group closely spaced casualties into one reflow.
            constexpr Tick CloseAfterTicks = 32;
            constexpr Tick RetryAfterTicks = 10;
            const auto elapsed = w.tick - std::min(w.tick, r.ranged_gap_since);
            if ((voice_close && (w.tick - r.officer_order.started_tick) % RetryAfterTicks == 0) ||
                (r.ranged_gap_since && elapsed >= CloseAfterTicks && (elapsed - CloseAfterTicks) % RetryAfterTicks == 0))
                CloseCasualtyGaps(w, r, true);
        }
        if (!contact || !ordered_retreat)
            r.retreat_waypoint.reset();
        if (r.ai_action == OrderType::MoveTo && !shared_step[index] &&
            (!r.march_lane || r.march_lane->detour.empty())) {
            while (r.waypoint < r.route.size() && r.route[r.waypoint] == r.pose) {
                ++r.waypoint;
                r.march_lane.reset();
            }
        }
        const bool has_waypoint = r.waypoint < r.route.size();
        const bool can_detour = has_waypoint && r.ai_action == OrderType::MoveTo &&
                                !deploying && !locked && !r.panic && !shared_step[index];
        const OrderId route_order = r.order && r.order->status == OrderStatus::Active ? r.order->id : OrderId{};
        if (r.march_lane && (!can_detour || r.march_lane->order != route_order ||
            (r.march_lane->yield_to && !r.march_lane->detour.empty() && ManuallyLedMarch(w, r)) ||
            r.march_lane->waypoint != r.route[r.waypoint] || r.march_lane->goal != r.route.back()))
            r.march_lane.reset();
        const bool can_back_out = contact && ordered_retreat && (has_waypoint || contact->Engaged(r));
        bool waiting_in_pocket = false;
        if (r.march_lane && r.march_lane->yield_to && r.march_lane->next == 2) {
            const auto &lane = *r.march_lane;
            const auto *owner = FindRegiment(w, lane.yield_to);
            if (owner && ActiveMarch(*owner))
                waiting_in_pocket = MarchNeedsRoom(*owner, {lane.detour.back(), r.pose.yaw}, Footprint(r));
        }
        bool reassembling = IsRecoveringFromMelee(w, r);
        if (regiment_tactics && !withdrawing && !r.panic && !r.pursuit_target && r.separate_since) {
            constexpr Tick SeparationReformTicks = 12;
            const auto elapsed = w.tick - std::min(w.tick, r.separate_since);
            const float tolerance = std::max(.4f, r.formation.spacing_m * .55f);
            const bool out_of_rank = std::ranges::any_of(r.units, [&](const auto id) {
                const auto &unit = *FindUnit(w, id);
                return unit.control != ControlMode::PlayerControlled && !unit.skirmisher &&
                       !unit.skirmisher_returning &&
                       Distance(unit.pose.position, unit.slot.position) > tolerance;
            });
            reassembling = reassembling || elapsed < SeparationReformTicks || (out_of_rank && elapsed < 40);
            if (!reassembling) {
                r.separate_since = 0;
                if (!out_of_rank)
                    w.events.push_back({{w.next_event_id++}, w.tick + 1, EventKind::FormationReformed,
                                        {}, {}, r.id, 0.f, "ranks reassembled after separation"});
            }
        }
        if (evading) {
            r.pose.position = r.pose.position + escape;
        } else if (!waiting_in_pocket && !shared_step[index] &&
            ((!deploying && !refiling_corridor) || r.panic) && !locked &&
            (!reassembling || driving_past) && (r.retreat_waypoint || has_waypoint || can_back_out)) {
            Pose next = r.pose;
            const bool detouring = r.march_lane && r.march_lane->next < r.march_lane->detour.size();
            const auto target = r.retreat_waypoint ? Pose{*r.retreat_waypoint, r.pose.yaw}
                                : detouring      ? Pose{r.march_lane->detour[r.march_lane->next], r.pose.yaw}
                                : has_waypoint   ? r.route[r.waypoint]
                                                 : r.pose;
            const float pressure_factor = 1.f - .35f * r.artillery_pressure;
            // Fleeing figures turn to run without waiting for the whole formation to wheel.
            const float turn_rate = regiment_tactics
                ? r.turn_rate * HorseCavalryTuning(lead).turn_scale : r.turn_rate;
            float turn_limit = regiment_tactics && r.panic ? std::max(r.turn_rate, 2 * Pi) * dt
                : turn_rate * dt * fatigue_factor * (disordered ? .65f : 1.f) * pressure_factor;
            const float requested_turn = Angle(target.yaw - r.pose.yaw);
            const float speed = FormationTravelSpeed(w, r) * climb;
            float movement_budget = speed * dt;
            float wheel_radius = 0.f;
            float rank_budget = movement_budget;
            if (!r.panic && r.follow_position != RegimentFollowPosition::BehindOfficer) {
                const float post_radius = Distance(r.pose.position, RankCommandPost(r, r.follow_position).position);
                if (post_radius > .001f)
                    turn_limit = std::min(turn_limit, movement_budget / post_radius);
            }
            if (regiment_tactics && !r.panic && speed > 0.f && requested_turn != 0.f) {
                const auto footprint = Footprint(r);
                wheel_radius = std::hypot(footprint.width_m * .5f - r.formation.body_radius_m,
                                          footprint.depth_m * .5f - r.formation.body_radius_m);
                rank_budget *= pressure_factor;
                // A wide formation wheels at the walking pace of its outer file.
                // Its center cannot turn faster than that file can reach its next slot.
                if (wheel_radius > 0.f) {
                    turn_limit = std::min(turn_limit, rank_budget / wheel_radius);
                    const float planned_turn = std::clamp(requested_turn, -turn_limit, turn_limit);
                    const float ground = WheelGroundFactor(w, r, planned_turn, dt, fatigue_factor,
                                                          disordered, pressure_factor, march_scale);
                    turn_limit = std::abs(planned_turn) * ground;
                    rank_budget *= ground;
                }
            }
            const float turn = std::clamp(requested_turn, -turn_limit, turn_limit);
            next.yaw = Angle(r.pose.yaw + turn);
            const auto delta = target.position - r.pose.position;
            const float distance = Length(delta);
            const bool rolling = w.scenario.rules.tactical_command && regiment_tactics &&
                !w.scenario.fortress && !r.flight_capable && !r.panic && !withdrawing &&
                r.formation.shape == FormationShape::Rectangle && distance > .001f &&
                std::abs(requested_turn) > .00001f && std::abs(requested_turn) < Pi * .6f;
            if (rolling || std::abs(Angle(target.yaw - next.yaw)) < .01f) {
                if (rolling) {
                    const float travel = rank_budget / (distance + wheel_radius * std::abs(requested_turn));
                    const float wheel = turn_limit / std::abs(requested_turn);
                    movement_budget = distance * std::min({travel, wheel, 1.f});
                } else if (wheel_radius > 0.f)
                    movement_budget = std::max(0.f, rank_budget - wheel_radius * std::abs(turn));
                next.position = Towards(r.pose.position, target.position, movement_budget);
                if (w.scenario.hill && !high_flight) {
                    const auto step = next.position - r.pose.position;
                    next.position = r.pose.position + step *
                        HillUphillSpeedMultiplier(*w.scenario.hill, r.pose.position, next.position, troop, speed);
                }
                const auto step = next.position - r.pose.position;
                const float terrain = high_flight ? 1.f : TerrainSpeedMultiplier(r.pose.position, next.position,
                    speed_terrain, troop, speed);
                next.position = Towards(r.pose.position, target.position, Length(step) * terrain);
                if (rolling)
                    next.yaw = Angle(r.pose.yaw + requested_turn *
                        std::min(1.f, Distance(r.pose.position, next.position) / distance));
            }
            const auto footprint = Footprint(r);
            const auto sweep = [&](Pose destination) {
                return FormationMotionLimit(w, r, r.pose, destination, footprint);
            };
            const RegimentState *blocker = nullptr;
            const auto *march_arrival = contact && can_detour && !detouring && !r.march_corridor &&
                UsesAlliedGroundPassage(w, r)
                ? &r.route.back() : nullptr;
            const float fraction = r.retreat_waypoint || has_waypoint
                ? FormationMotionLimit(w, r, r.pose, next, footprint, can_detour ? &blocker : nullptr,
                                       march_arrival) : 0.f;
            if (auto *observer = command::CurrentExecutionObserver(); observer && (r.retreat_waypoint || has_waypoint))
                observer->Sweep(r.id, Distance(r.pose.position, next.position), fraction,
                                blocker ? blocker->id : RegimentId{});
            if (regiment_tactics && w.scenario.rules.individual_rout && r.panic && has_waypoint &&
                next != r.pose && fraction < .001f) {
                r.individual_routing = true;
                r.march_launch_age = 0.f;
                r.route.clear();
                r.waypoint = 0;
                r.decision_tick = 0;
                continue;
            }
            if (can_detour && next != r.pose && fraction < .001f) {
                if (!r.march_lane)
                    r.march_lane = MarchLane{.waypoint = r.route[r.waypoint], .goal = r.route.back(),
                                             .order = route_order, .detour = {}};
                auto &lane = *r.march_lane;
                lane.stalled_seconds = std::min(MarchLane::StallSeconds, lane.stalled_seconds + dt);
                if (lane.stalled_seconds >= MarchLane::StallSeconds) {
                    if (!detouring && blocker && blocker->team == r.team &&
                        ActiveMarch(r) && ActiveMarch(*blocker)) {
                        const bool new_blocker = lane.yield_to != blocker->id;
                        const bool retry = new_blocker || w.tick % 40 == r.id.value % 40;
                        if (retry) {
                            const auto &other_lane = blocker->march_lane;
                            const bool already_yielding = other_lane && other_lane->yield_to == r.id &&
                                                          !other_lane->detour.empty();
                            if (!ManuallyLedMarch(w, r) && !already_yielding && !HasMarchPriority(w, r, *blocker) &&
                                MarchNeedsRoom(*blocker, r.pose, footprint))
                                lane.detour = FindYieldPocket(w, r, *blocker, troop, footprint);
                            lane.yield_to = blocker->id;
                            lane.recovery_attempts = 0;
                            if (new_blocker || !lane.detour.empty()) {
                                const auto reason = lane.detour.empty() ? "waiting for allied regiment "
                                                                        : "yielding march lane to regiment ";
                                w.events.push_back({{w.next_event_id++}, w.tick + 1, EventKind::DecisionTrace,
                                    {}, {}, r.id, 0.f, reason + std::to_string(blocker->id.value)});
                            }
                        }
                    } else if (detouring) {
                        lane.detour.clear();
                        lane.next = 0;
                        lane.yield_to = {};
                        lane.stalled_seconds = 0.f;
                    } else if (lane.recovery_attempts < MarchLane::MaxAttempts) {
                        lane.yield_to = {};
                        if (next.yaw == r.pose.yaw && next.position != r.pose.position)
                            lane.detour = FindMarchDetour(w, r, next, r.route[r.waypoint], troop, footprint);
                        ++lane.recovery_attempts;
                        lane.stalled_seconds = 0.f;
                    }
                }
            }
            if (r.retreat_waypoint || (has_waypoint && fraction >= .001f)) {
                next = {r.pose.position + (next.position - r.pose.position) * fraction,
                        r.pose.yaw + Angle(next.yaw - r.pose.yaw) * fraction};
                if (r.march_lane && next != r.pose) {
                    if (detouring || r.march_lane->recovery_attempts != 0)
                        r.march_lane->stalled_seconds = 0.f;
                    else
                        r.march_lane.reset();
                }
                const auto before_step = r.pose.position;
                r.pose = next;
                if (w.scenario.rules.hero_era != HeroEra::None)
                    RecordHeroMovement(w, r, before_step);
                const bool arrived = Distance(next.position, target.position) < .001f &&
                    std::abs(Angle(next.yaw - target.yaw)) < .001f;
                if (arrived && rolling && fraction >= .99999f)
                    r.pose = target;
                if (r.retreat_waypoint) {
                    if (arrived || fraction < .001f) {
                        r.retreat_waypoint.reset();
                        r.decision_tick = 0;
                    }
                } else if (arrived && detouring) {
                    auto &lane = *r.march_lane;
                    if (++lane.next == lane.detour.size()) {
                        if (!lane.yield_to)
                            FinishMarchDetour(r, lane);
                        r.march_lane.reset();
                    }
                } else if (arrived) {
                    ++r.waypoint;
                    r.march_lane.reset();
                }
            } else if (can_back_out && speed > 0.f) {
                const auto right = Right(r.pose.yaw);
                const auto &deployed = w.scenario.regiments[index].pose.position;
                const auto retreat_goal = r.ai_action == OrderType::FallBack && r.order ?
                                              r.order->point : RegimentRallyPoint(w, r);
                const auto shoulder = right * (Dot(retreat_goal - deployed, right) < 0.f ? -1.f : 1.f);
                const auto back = Forward(r.pose.yaw) * -1.f;
                std::array escape_directions{r.panic ? r.rout_direction : Vec3{},
                                             back, shoulder, shoulder * -1.f};
                if (Dot(back, retreat_goal - r.pose.position) <= 0.f)
                    std::swap(escape_directions[1], escape_directions[2]);
                const auto threats = regiment_tactics ? RetreatThreats(w, r) : RetreatThreats{};
                // Clear enough space for the navigation grid to snap to a new cell.
                // Commit to the full step before letting the planner choose another route.
                const float reach = std::clamp(r.formation.spacing_m * 1.5f, 1.5f, 3.f);
                const auto take_step = [&](Vec3 direction) {
                    if (Length(direction) < .5f)
                        return false;
                    Pose withdrawal{r.pose.position + direction * reach, r.pose.yaw};
                    if (const auto &field = w.scenario.field_bounds) {
                        const auto limit = TerrainFieldInset(*field, r.pose.yaw, .5f * footprint.depth_m,
                                                             .5f * footprint.width_m);
                        withdrawal.position.x = std::clamp(withdrawal.position.x, -limit.x, limit.x);
                        withdrawal.position.y = std::clamp(withdrawal.position.y, -limit.y, limit.y);
                    }
                    const float clear = sweep(withdrawal);
                    const auto step = (withdrawal.position - r.pose.position) * clear;
                    if (Length(step) < .85f || !threats.Clears(r.pose.position, r.pose.position + step))
                        return false;
                    r.retreat_waypoint = r.pose.position + step;
                    r.route.clear();
                    r.waypoint = 0;
                    return true;
                };
                const auto away = threats.Away();
                const bool stepped_away = Length(away) > .01f &&
                    std::ranges::any_of(RetreatDirections(away), take_step);
                if (!stepped_away)
                    for (const auto direction : escape_directions)
                        if (take_step(direction))
                            break;
            }
        }
        const float advance = Dot(r.pose.position - previous.position, Forward(r.pose.yaw));
        if (regiment_tactics && r.cavalry_phase == CavalryPhase::Approach) {
            const bool wheeled = std::ranges::any_of(r.units, [&](UnitId id) {
                return FindUnit(w, id)->platform == BattlePlatform::ScythedChariot;
            });
            const float wheeling = std::abs(Angle(r.pose.yaw - previous.yaw));
            const float minimum_charge_step = std::max(.5f, std::min(r.speed, lead.speed) *
                                                               .55f * fatigue_factor) * dt;
            // Contact freezes the anchor before the front riders are within striking reach.
            const bool riders_still_closing = locked && r.charge_runup_m > 0.f &&
                std::ranges::any_of(r.units, [&](UnitId id) {
                    const auto &rider = *FindUnit(w, id);
                    return IsHorseCavalry(rider) && IsFormationFrontRank(r, rider) &&
                        contact->ForwardMovement(rider, Forward(r.pose.yaw)) >= minimum_charge_step;
                });
            const bool lost_momentum = IsHorseCavalry(lead) && advance < minimum_charge_step &&
                !riders_still_closing;
            if (lost_momentum || wheeling > .05f || (wheeling > .0001f && advance <= 0.f) || advance < 0.f ||
                TerrainForbidsCharge(previous.position, r.pose.position, w.scenario.obstacles, wheeled))
                r.charge_runup_m = 0.f;
            else if (advance > 0.f && (!IsHorseCavalry(lead) || !r.melee_engaged))
                r.charge_runup_m = std::min(12.f, r.charge_runup_m + advance);
        }
        if (regiment_tactics && advance > 0.f && r.order &&
            r.order->pace == MovementPace::Run)
            r.fatigue = std::min(1.f, r.fatigue + .025f * dt);
        if (regiment_tactics && !locked && r.pose == previous)
            r.fatigue = std::max(0.f, r.fatigue - .025f * dt);
        const bool opening_files = approaching.regiment == &r && !locked && !deploying && !withdrawing;
        const bool command_files = !locked && !deploying && !withdrawing && HasCommandFiles(r);
        if (opening_files || command_files)
            SetCommandFiles(w, r, opening_files ? approaching.position : r.follow_position, escorts);
        else
            SetFormationSlots(r.slots, r.formation, r.pose, uint32_t(r.slots.size()), regiment_tactics && r.panic);
        if (previous_waypoint < r.route.size() && r.waypoint == r.route.size() &&
            !locked && !deploying && !withdrawing && IsHorseCavalry(lead))
            ReformMountedMarchRanks(w, r);
        const bool magic_ring = FaceMagicRingSlots(w, r);
        if (regiment_tactics && r.formation.shape == FormationShape::Rectangle &&
            !locked && !r.panic && !deploying && !withdrawing &&
            r.waypoint >= r.route.size() && !r.following_officer && !opening_files)
            AssignCoverGuardSlots(w, r);
        constexpr float LaunchWindow = .60f;
        const float launch_before = r.march_launch_age;
        const auto translation = r.pose.position - previous.position;
        const float march_distance = Length(translation);
        const bool stage_movement = regiment_tactics && r.units.size() > 1 && !r.panic &&
            !withdrawing && !deploying && !locked && dt > 0.f;
        const bool wheeling_ranks = std::abs(Angle(r.pose.yaw - previous.yaw)) > .0001f;
        const bool moving_ranks = stage_movement && !wheeling_ranks && march_distance > .0001f;
        // A wheel moves the ranks as a block. A short pause retains the launch progress.
        r.march_launch_age = !stage_movement ? 0.f :
            moving_ranks || wheeling_ranks ? std::min(LaunchWindow, launch_before + dt) :
            std::max(0.f, launch_before - 1.15f * dt);
        const auto march_axis = moving_ranks ? translation * (1.f / march_distance) : Vec3{};
        const bool launching = moving_ranks && launch_before < LaunchWindow;
        float leading_edge = 0.f;
        if (launching)
            for (const auto &post : r.slots)
                leading_edge = std::max(leading_edge, Dot(post.position - r.pose.position, march_axis));

        const float pace = PaceMultiplier(w, r);
        const bool guard_stance = regiment_tactics && IsHolding(r.ai_action) && !r.panic &&
                                  !r.following_officer && r.pose.position == previous.position;
        const bool back_step = evading || (regiment_tactics && r.ai_action == OrderType::FallBack &&
            !r.panic && r.order && PreserveFallbackFacing(w, r, r.order->point));
        const bool yield_for_officer = contact && !opening_files && !command_files && !locked && !r.panic && !withdrawing &&
            contact->CanYieldForOfficer(r);
        const bool can_rejoin_across_allies = contact && !locked && !deploying && !withdrawing &&
            UsesAlliedGroundPassage(w, r, true);
        const bool refiling = contact && regiment_tactics && r.pose == previous && !locked &&
            !r.panic && !deploying && !withdrawing && !yield_for_officer &&
            !r.following_officer && !r.melee_engaged;
        std::optional<std::vector<FormationBlock>> rejoin_allies;
        std::vector<Obstacle> rejoin_terrain;
        const auto *prepared = !movement_preparation.empty() && movement_preparation[index].available
            ? &movement_preparation[index] : nullptr;
        const bool level_march = prepared && moving_ranks && w.scenario.hill &&
            prepared->OnLevelCastleTownGround(*w.scenario.hill);
        const bool direct_march = prepared && moving_ranks && !launching && !back_step &&
            !yield_for_officer && escorts.empty() && r.formation.shape == FormationShape::Rectangle &&
            prepared->blocking_terrain.empty() && speed_terrain.empty() &&
            (!w.scenario.hill || high_flight || level_march);
        const bool siege_attackers = IsSiegeAttacker(w, r.team);
        // A quiet regiment with unchanged posts has no figure movement to
        // resolve. Re-evaluate the proof every step so orders, threats and
        // figures displaced by collisions immediately restore the full pass.
        const bool quiet = prepared && stage_movement && !magic_ring && !reassembling &&
            IsHolding(r.ai_action) && !r.following_officer && !r.melee_engaged &&
            r.waypoint >= r.route.size() && r.pose == previous &&
            !yield_for_officer && escorts.empty() && (!siege_attackers || w.siege_equipment.empty()) &&
            (melee_windup.empty() || !melee_windup[index]) &&
            (!contact || !contact->CanAcquire(lead)) && std::isfinite(dt);
        if (quiet && std::ranges::all_of(prepared->figures, [&](const auto &figure) {
                const auto &unit = w.units[figure.index];
                const float speed = mobility * RankRefillSpeed(unit, pace, fatigue_factor, disordered,
                                                               1.f - .35f * r.artillery_pressure);
                return AtUnchangedPost(unit, r.slots, speed);
            }))
            continue;
        const size_t figure_count = prepared ? prepared->figures.size() : r.units.size();
        for (size_t figure_index = 0; figure_index < figure_count; ++figure_index) {
            const auto *figure = prepared ? &prepared->figures[figure_index] : nullptr;
            auto *u = figure ? &w.units[figure->index] : FindUnit(w, r.units[figure_index]);
            if (!u || !u->alive || u->control == ControlMode::PlayerControlled ||
                IsTimeSuspended(w, r.id, u->id) || HoldClearedGateBlocker(w, *u, r))
                continue;
            if (u->slot_index >= r.slots.size())
                continue;
            if (siege_attackers && IsFortressAssaultTrooper(w, *u))
                continue;
            const bool aligned = direct_march && u->pose.position == u->slot.position;
            u->slot = r.slots[u->slot_index];
            if (figure ? figure->equipment_crew : IsSiegeEquipmentCrew(w, u->id))
                continue;
            if (u->kneeling_fire_tick && u->platform == BattlePlatform::None &&
                (!locked || u->skirmisher) && !withdrawing)
                continue;
            if (contact && !locked && siege_attackers && !w.siege_equipment.empty()) {
                const auto yield = FortressRamClearanceGoal(w, r, *u, u->slot.position);
                if (yield != u->slot.position) {
                    contact->AdvanceEscort(*u, {yield, u->pose.yaw}, u->speed, dt);
                    continue;
                }
            }
            if (contact && (u->skirmisher || u->skirmisher_returning)) {
                contact->AdvanceSkirmisher(*u, r, dt * mobility);
                continue;
            }
            const auto *escort = FindRegimentEscort(escorts, u->id);
            if (locked && !escort &&
                (!HasOutwardRanks(r.formation.shape) || IsAtFormationPost(r, *u)))
                continue;
            if (contact && contact->HoldForWindup(*u))
                continue;
            const auto from = u->pose.position;
            const auto station = escort && !command_files && !opening_files ? EscortStation(w, r, *u, *escort) : u->slot;
            const bool returning = u->control == ControlMode::Returning || r.pose == previous;
            const float slot_scale = !escort && !yield_for_officer && !locked && !deploying && !back_step
                ? (returning || voice_close ? reform_scale : march_scale) : 1.f;
            float refill_speed = mobility * RankRefillSpeed(*u, pace * slot_scale, fatigue_factor, disordered,
                                                           1.f - .35f * r.artillery_pressure);
            if (escort && !command_files && station != u->slot && contact) {
                const float escort_speed = escort->leader->control == ControlMode::PlayerControlled
                    ? u->speed * 1.1f * fatigue_factor * mobility : refill_speed;
                contact->AdvanceEscort(*u, station, escort_speed, dt);
                continue;
            }
            auto goal = yield_for_officer && !escort ? contact->OfficerClearanceGoal(*u, r)
                                                    : station.position;
            if (!contact && !locked && !escort && siege_attackers && !w.siege_equipment.empty())
                goal = FortressRamClearanceGoal(w, r, *u, goal);
            const float radius = contact ? contact->BodyRadius(*u) : r.formation.body_radius_m;
            const float regroup_distance = 2.f * r.formation.spacing_m;
            if (can_rejoin_across_allies && !escort && !yield_for_officer && u->platform == BattlePlatform::None &&
                Dot(goal - from, goal - from) > regroup_distance * regroup_distance) {
                if (!rejoin_allies) {
                    rejoin_allies.emplace();
                    // Bound the lagging figures' routes before inspecting terrain near allies.
                    const auto shape = Footprint(r);
                    float reach_squared = .25f * (shape.depth_m * shape.depth_m + shape.width_m * shape.width_m);
                    for (const auto member : r.units) {
                        const auto *rejoining = FindUnit(w, member);
                        if (!rejoining || !rejoining->alive || rejoining->control == ControlMode::PlayerControlled ||
                            rejoining->skirmisher || rejoining->skirmisher_returning)
                            continue;
                        const auto offset = rejoining->pose.position - r.pose.position;
                        reach_squared = std::max(reach_squared, offset.x * offset.x + offset.y * offset.y);
                    }
                    const float body_margin = 1.5f * (r.formation.body_radius_m + .08f);
                    const float reach = std::sqrt(reach_squared) + body_margin;
                    float terrain_reach = reach;
                    for (const auto &other : w.regiments) {
                        if (other.id == r.id || other.team != r.team || other.units.empty())
                            continue;
                        const auto size = Footprint(other);
                        const float range = reach + .5f * (size.depth_m + size.width_m);
                        const auto offset = other.pose.position - r.pose.position;
                        if (offset.x * offset.x + offset.y * offset.y <= range * range &&
                            CanPassAlliedFormation(w, r, other)) {
                            rejoin_allies->push_back({other.pose, size});
                            terrain_reach = std::max(terrain_reach, range + .5f * (size.depth_m + size.width_m) +
                                                                   3.f * body_margin + .16f);
                        }
                    }
                    if (!rejoin_allies->empty()) {
                        const auto center = r.pose.position;
                        for (const auto &box : w.scenario.obstacles)
                            if (TerrainBlocksMovement(box) && box.min_x < center.x + terrain_reach &&
                                box.max_x > center.x - terrain_reach && box.min_y < center.y + terrain_reach &&
                                box.max_y > center.y - terrain_reach)
                                rejoin_terrain.push_back(box);
                    }
                }
                goal = AlliedRankRejoinGoal(w, from, goal, radius, *rejoin_allies, rejoin_terrain);
            }
            if (locked)
                refill_speed *= .65f;
            // A unit already in place has no terrain segment to traverse. Preserve the
            // original arithmetic for unusual inputs where it can change float bit patterns.
            if (from == goal && !HasNegativeZero(from) &&
                !HasNegativeZero(goal) && std::isfinite(dt) && dt >= 0.f &&
                std::isfinite(refill_speed) &&
                (refill_speed == 0.f || refill_speed >= std::numeric_limits<float>::min())) {
                u->pose.yaw = u->slot.yaw;
                if (magic_ring && !r.panic)
                    FaceMagicCircleCenter(u->pose, r.pose.position);
                if (u->control == ControlMode::Returning && goal == u->slot.position)
                    u->control = ControlMode::FormationControlled;
                continue;
            }
            const auto to_goal = goal - from;
            const float goal_gap_squared = Dot(to_goal, to_goal);
            const bool infantry = u->troop != UnitTroop::Mounted && u->platform == BattlePlatform::None;
            const bool close_guard_step = infantry && guard_stance && goal_gap_squared <= 1.f &&
                Dot(to_goal, Forward(u->slot.yaw)) < -.001f;
            if (close_guard_step)
                refill_speed *= .5f;
            float move_time = dt;
            if (moving_ranks && !escort && !yield_for_officer && u->control == ControlMode::FormationControlled &&
                !IsSiegeEngine(u->platform)) {
                const float spacing = r.formation.spacing_m;
                if (launching) {
                    const float depth = leading_edge - Dot(u->slot.position - r.pose.position, march_axis);
                    const float rank = std::clamp(depth / spacing, 0.f, 5.f);
                    const float file_delay = .0125f * float((u->id.value * 5u) % 7u);
                    const float delay = .085f * rank + file_delay;
                    move_time = std::clamp(launch_before + dt - delay, 0.f, dt);
                    if (move_time == 0.f)
                        continue;
                }
                const float lag = Dot(to_goal, march_axis);
                // Close the distance opened by the signal while staying in the same file.
                if (lag > march_distance + .03f &&
                    goal_gap_squared - lag * lag < .12f * spacing * spacing)
                    refill_speed *= 1.f + .18f * std::clamp((lag - march_distance) / spacing, 0.f, 1.f);
            }
            // Once aligned and at full march, take the common rank translation
            // straight to the new post whenever the regular stride reaches it.
            if (aligned && u->control == ControlMode::FormationControlled &&
                station.position == goal && infantry && goal_gap_squared <= 1.f &&
                advance >= -.001f && prepared->ContainsSweep(from, goal, radius) &&
                Length(to_goal) <= refill_speed * move_time &&
                (!level_march || from + to_goal == goal)) {
                u->pose.position = contact ? contact->Constrain(*u, goal, refill_speed, move_time) : goal;
                u->pose.yaw = u->slot.yaw;
                if (magic_ring)
                    FaceMagicCircleCenter(u->pose, r.pose.position);
                continue;
            }
            Vec3 destination = Towards(from, goal, refill_speed * move_time);
            if (w.scenario.hill && !high_flight) {
                const bool level = level_march && prepared->ContainsSweep(from, destination, 0.f);
                destination = from + (destination - from) *
                    (level ? 1.f : HillUphillSpeedMultiplier(*w.scenario.hill, from, destination, u->troop,
                                                             refill_speed));
            }
            const float terrain = high_flight ? 1.f : TerrainSpeedMultiplier(from, destination, speed_terrain,
                                                         u->troop, refill_speed);
            destination = Towards(from, goal, Distance(from, destination) * terrain);
            const auto terrain_obstacles = prepared && prepared->ContainsSweep(from, destination, radius)
                ? std::span<const Obstacle>{prepared->blocking_terrain}
                : std::span<const Obstacle>{w.scenario.obstacles};
            const float fraction = UnitTerrainSweep(w, terrain_obstacles, from, destination, radius, high_flight);
            if (fraction < 1.f)
                destination = u->pose.position + (destination - u->pose.position) * fraction;
            const float bypass_speed = !r.panic && !withdrawing && !deploying &&
                !IsSiegeEngine(u->platform) ? refill_speed : 0.f;
            if (!contact)
                u->pose.position = destination;
            else if ((command_files || opening_files || (refiling && !escort)) && goal == u->slot.position)
                u->pose.position = contact->ConstrainToPost(*u, destination, bypass_speed, move_time, escorts, command_files || opening_files);
            else
                u->pose.position = contact->Constrain(*u, destination, bypass_speed, move_time);
            const bool face_motion = regiment_tactics && (r.panic || (!back_step && !close_guard_step &&
                (advance < -.001f || u->troop == UnitTroop::Mounted || goal_gap_squared > 1.f)));
            const auto moved = u->pose.position - from;
            u->pose.yaw = face_motion && moved.x * moved.x + moved.y * moved.y > .000001f
                ? std::atan2(moved.y, moved.x) : u->slot.yaw;
            if (magic_ring && !r.panic)
                FaceMagicCircleCenter(u->pose, r.pose.position);
            if (u->control == ControlMode::Returning &&
                goal == u->slot.position &&
                Distance(u->pose.position, u->slot.position) < .01f)
                u->control = ControlMode::FormationControlled;
        }
    }
}
} // namespace battle
