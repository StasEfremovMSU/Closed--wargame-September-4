#include "ArmyStaff.h"
#include "CommandBrainCommon.h"
#include "FieldCombat.h"
#include "LocalMelee.h"
#include "battle/Formation.h"
#include "battle/Navigation.h"
#include "battle/command/Services.h"
#include <map>

namespace battle::command {
namespace {
constexpr float StaffRadius = .22f;
constexpr float DeliveryReach = 2.f;
constexpr float StationReach = 1.5f;

const OfficerSpec *Officer(const World &world, OfficerId id) {
    const auto found = std::ranges::lower_bound(world.officers, id, {}, &OfficerSpec::id);
    return found != world.officers.end() && found->id == id ? &*found : nullptr;
}

const UnitState *Commander(const World &world, NodeId id) {
    const auto *node = FindNode(world.command_state->hierarchy, id);
    const auto *officer = node ? Officer(world, node->commander) : nullptr;
    const auto *unit = officer ? FindUnit(world, officer->unit) : nullptr;
    return unit && unit->alive ? unit : nullptr;
}

const OfficerSpec *StaffOfficer(const World &world, const SupportAssignment &staff) {
    const auto *officer = Officer(world, staff.officer);
    return officer && officer->role == ArmyStaffOfficerRole ? officer : nullptr;
}

bool Clear(const World &world, Vec3 from, Vec3 to) {
    return UnitTerrainLimit(world, from, to, StaffRadius) >= 1.f &&
           (!world.scenario.hill ||
            HillSegmentPassable(*world.scenario.hill, from, to, UnitTroop::Mounted));
}

Vec3 BoundStaffPosition(const World &world, Vec3 goal) {
    if (const auto &bounds = world.scenario.field_bounds) {
        const float width = std::max(0.f, bounds->half_width_m - StaffRadius);
        const float height = std::max(0.f, bounds->half_height_m - StaffRadius);
        goal.x = std::clamp(goal.x, -width, width);
        goal.y = std::clamp(goal.y, -height, height);
    }
    return goal;
}

Vec3 StaffPost(const World &world, Pose commander, Vec3 offset) {
    for (float fraction : {1.f, .75f, .5f, .25f}) {
        const auto home = BoundStaffPosition(world, commander.position + offset * fraction);
        if (Clear(world, home, home))
            return home;
    }
    return BoundStaffPosition(world, commander.position);
}

Vec3 StaffHome(const World &world, Pose commander, SupportDuty duty, size_t index) {
    return StaffPost(world, commander, ArmyStaffStation(commander, duty, index).position - commander.position);
}

PathResult StaffPath(const World &world, const UnitState &rider, Vec3 goal, const NavigationService &navigation) {
    PathRequest request{.start = rider.pose, .goal = goal,
                        .footprint = {StaffRadius * 2, StaffRadius * 2}};
    if (world.scenario.hill)
        request.segment_clear = [&](Pose a, Pose b) {
            return HillSegmentPassable(*world.scenario.hill, a.position, b.position, rider.troop);
        };
    return navigation.FindPath(request);
}

void TurnRider(UnitState &rider, float yaw) {
    const auto turn = std::remainder(yaw - rider.pose.yaw, 2 * Pi);
    rider.pose.yaw += std::clamp(turn, -.2f, .2f);
}

bool Ride(World &world, UnitState &rider, Vec3 goal, const NavigationService &navigation, bool face_motion = true) {
    goal = BoundStaffPosition(world, goal);
    const Vec3 from = rider.pose.position;
    if (Clear(world, from, goal)) {
        rider.slot.position = goal;
    } else if (Distance(from, rider.slot.position) <= .04f || !Clear(world, from, rider.slot.position)) {
        const auto path = StaffPath(world, rider, goal, navigation);
        if (path.status != Status::Ok)
            return false;
        rider.slot.position = from;
        for (const auto &waypoint : path.waypoints) {
            if (!Finite(waypoint) || !Clear(world, from, waypoint.position))
                break;
            rider.slot.position = waypoint.position;
        }
        if (Distance(from, rider.slot.position) <= .04f)
            return false;
    }

    const auto delta = rider.slot.position - from;
    const float distance = Length(delta);
    if (distance <= .04f)
        return true;
    constexpr float dt = .05f;
    Vec3 travel = delta * (std::min(distance, rider.speed * dt) / distance);
    if (world.scenario.hill)
        travel = travel * HillUphillSpeedMultiplier(*world.scenario.hill, from, from + travel,
                                                     rider.troop, rider.speed);
    rider.pose.position = from + travel;
    if (face_motion)
        TurnRider(rider, std::atan2(delta.y, delta.x));
    return true;
}

std::optional<Vec3> NearestThreat(const World &world, const UnitState &general, NodeId army) {
    const auto &hierarchy = world.command_state->hierarchy;
    const auto *profile = FindProfile(hierarchy, FindNode(hierarchy, army)->commander);
    const float range = profile ? profile->command_radius_m.value_or(RegimentSightRange) : RegimentSightRange;
    const auto origin = general.pose.position;
    const auto team = UnitTeam(world, general);
    float best = range * range;
    std::optional<Vec3> threat;
    for (const auto &unit : world.units) {
        const auto point = unit.pose.position;
        const auto delta = point - origin;
        const float distance = Dot(delta, delta);
        if (!unit.alive || distance > best || (threat && distance == best))
            continue;
        const auto *company = FindRegiment(world, unit.regiment);
        if (company ? company->team == team || company->panic : unit.independent_team == team)
            continue;
        if (!HasLineOfSight(origin, point, world.scenario.obstacles) || SmokeObscures(world, origin, point) ||
            (world.scenario.hill && !HillHasLineOfSight(*world.scenario.hill, origin, point)))
            continue;
        best = distance;
        threat = delta;
    }
    return threat;
}

void ScreenGeneral(World &world, const NavigationService &navigation, NodeId army,
                   std::vector<std::pair<OfficerId, UnitState *>> &guards) {
    const auto *general = Commander(world, army);
    if (!general)
        return;
    const auto threat = NearestThreat(world, *general, army);
    const auto post = general->pose;
    const float yaw = threat ? std::atan2(threat->y, threat->x) : post.yaw;
    // Keep officer order across turns, closing the gaps left by casualties.
    std::ranges::sort(guards, {}, &std::pair<OfficerId, UnitState *>::first);
    // Narrow the angular step for larger escorts so even the outer guards stay in front.
    const float intervals = float(guards.size() - 1);
    const float angle_step = std::min(.64f, 2.4f / std::max(1.f, intervals));
    for (size_t i = 0; i < guards.size(); ++i) {
        auto &guard = *guards[i].second;
        Vec3 goal;
        if (threat) {
            const float angle = (float(i) - .5f * intervals) * angle_step;
            const float ahead = std::min(2.15f * std::cos(angle), .65f * std::hypot(threat->x, threat->y));
            const float side = 2.15f * std::sin(angle);
            goal = StaffPost(world, post, Forward(yaw) * ahead + Right(yaw) * side);
        } else {
            goal = StaffHome(world, post, SupportDuty::Bodyguard, i);
        }
        const bool at_post = Distance(guard.pose.position, goal) <= .6f;
        Ride(world, guard, goal, navigation, !at_post);
        if (at_post)
            TurnRider(guard, yaw);
    }
}

float HeadquartersClearance(const World &world, int32_t team, Vec3 from, Vec3 to) {
    float clearance = std::numeric_limits<float>::infinity();
    const auto travel = to - from;
    const auto distance_squared = Dot(travel, travel);
    for (const auto &enemy : world.regiments) {
        if (enemy.team == team || enemy.units.empty() || enemy.panic)
            continue;
        const auto offset = enemy.pose.position - from;
        const float along = distance_squared > .001f
            ? std::clamp(Dot(offset, travel) / distance_squared, 0.f, 1.f) : 0.f;
        const auto nearest = travel * along - offset;
        const auto size = Footprint(enemy);
        const float depth = std::max(0.f, std::abs(Dot(nearest, Forward(enemy.pose.yaw))) - .5f * size.depth_m);
        const float side = std::max(0.f, std::abs(Dot(nearest, Right(enemy.pose.yaw))) - .5f * size.width_m);
        clearance = std::min(clearance, std::hypot(depth, side));
    }
    return clearance;
}

void AdvanceArmyCommanders(World &world, const NavigationService &navigation) {
    if (!world.scenario.rules.regiment_tactics)
        return;
    const auto &hierarchy = world.command_state->hierarchy;
    for (const auto &army : hierarchy.nodes) {
        if (army.level != Level::Army)
            continue;
        const auto *officer = Officer(world, army.commander);
        auto *general = officer ? FindUnit(world, officer->unit) : nullptr;
        if (!general || !general->alive || general->regiment ||
            general->control == ControlMode::PlayerControlled)
            continue;
        const auto deployment = std::ranges::lower_bound(world.scenario.units, general->id, {}, &UnitSpec::id);
        if (deployment == world.scenario.units.end() || deployment->id != general->id)
            continue;
        const auto forward = Forward(deployment->pose.yaw);
        const float turn = std::remainder(deployment->pose.yaw - general->pose.yaw, 2 * Pi);
        general->pose.yaw += std::clamp(turn, -.2f, .2f);
        if (world.tick % 10 == army.id.value % 10 || world.tick == 0) {
            const auto right = Right(deployment->pose.yaw);
            float depth = std::numeric_limits<float>::max(), flank = 0.f;
            size_t count = 0;
            for (auto id : OwnedRegiments(hierarchy, army.id)) {
                const auto *line = FindRegiment(world, id);
                if (!line || line->units.empty() || line->panic)
                    continue;
                const auto size = Footprint(*line);
                const float extent = .5f * (std::abs(Dot(forward, Forward(line->pose.yaw))) * size.depth_m +
                    std::abs(Dot(forward, Right(line->pose.yaw))) * size.width_m);
                depth = std::min(depth, Dot(line->pose.position, forward) - extent);
                flank += Dot(line->pose.position, right);
                ++count;
            }
            if (count == 0) {
                general->slot.position = general->pose.position;
                continue;
            }
            const auto post = forward * (depth - 10.f) + right * (flank / float(count));
            const auto from = general->pose.position;
            constexpr float MinimumSeparation = 7.f;
            const float current = HeadquartersClearance(world, army.team, from, from);
            // If cavalry swings behind the front, try a shoulder post or move
            // farther to the rear. A headquarters already threatened may escape.
            bool moving_to_post = false;
            for (auto option : {post, post + right * 10.f, post - right * 10.f, post - forward * 10.f}) {
                option = BoundStaffPosition(world, option);
                if (HeadquartersClearance(world, army.team, from, option) + .01f < std::min(current, MinimumSeparation) ||
                    (current < MinimumSeparation && HeadquartersClearance(world, army.team, option, option) <= current))
                    continue;
                if ((moving_to_post = Ride(world, *general, option, navigation, false)))
                    break;
            }
            if (!moving_to_post)
                general->slot.position = from;
        } else if (Distance(general->pose.position, general->slot.position) > .35f) {
            Ride(world, *general, general->slot.position, navigation, false);
        }
    }
}

struct StaffRider {
    UnitState *unit{};
    NodeId army{};
    SupportDuty duty{};
    std::optional<Vec3> home;
    bool carrying{};
};

int Priority(const MessageEnvelope &message) {
    const auto *task = std::get_if<CommandTask>(&message.payload);
    return task ? task->priority : 0;
}

const CommandNode *ArmyOfGeneral(const World &world, UnitId general) {
    if (!world.command_state || !general)
        return nullptr;
    for (const auto &node : world.command_state->hierarchy.nodes)
        if (node.level == Level::Army) {
            const auto *officer = Officer(world, node.commander);
            if (officer && officer->unit == general && Commander(world, node.id))
                return &node;
        }
    return nullptr;
}

struct AdjutantDonor {
    RegimentId regiment;
    UnitId rider;
};

AdjutantDonor NearestAdjutantDonor(const World &world, const CommandNode &army, Vec3 post,
                                  const NavigationService *navigation = nullptr) {
    AdjutantDonor nearest{};
    float nearest_distance = std::numeric_limits<float>::max();
    for (const auto id : OwnedRegiments(world.command_state->hierarchy, army.id)) {
        const auto *r = FindRegiment(world, id);
        if (!r || r->units.size() < 2 || r->panic || r->melee_engaged || IsDeploying(world, *r))
            continue;
        const auto mounted = [&](UnitId member) {
            const auto *u = FindUnit(world, member);
            return u && u->alive && u->troop == UnitTroop::Mounted && u->platform == BattlePlatform::None;
        };
        const float distance = Distance(post, r->pose.position);
        if (distance > nearest_distance ||
            (distance == nearest_distance && nearest.regiment && id >= nearest.regiment) ||
            std::ranges::count_if(r->units, mounted) <= std::ptrdiff_t(r->units.size() / 2))
            continue;
        const UnitState *rider = nullptr;
        float best = std::numeric_limits<float>::max();
        for (auto member : r->units) {
            if (!mounted(member))
                continue;
            const auto *u = FindUnit(world, member);
            const float distance_to_post = Distance(post, u->pose.position);
            if (u->control != ControlMode::FormationControlled || !u->speed ||
                distance_to_post >= best ||
                std::ranges::any_of(world.officers, [member](const auto &officer) { return officer.unit == member; }))
                continue;
            if (navigation && !Clear(world, u->pose.position, post) &&
                StaffPath(world, *u, post, *navigation).status != Status::Ok)
                continue;
            best = distance_to_post;
            rider = u;
        }
        if (rider) {
            nearest_distance = distance;
            nearest = {id, rider->id};
        }
    }
    return nearest;
}
} // namespace

bool UsesStaffCourier(const World &world, NodeId sender, NodeId recipient) {
    if (!world.command_state || !sender)
        return false;
    const auto &hierarchy = world.command_state->hierarchy;
    const auto *source = FindNode(hierarchy, sender);
    const auto *target = FindNode(hierarchy, recipient);
    const auto *wing = target ? FindNode(hierarchy, target->parent) : nullptr;
    return source && target && source->level == Level::Army && target->level == Level::Group &&
           (target->parent == sender || (wing && wing->level == Level::Part && wing->parent == sender)) &&
           std::ranges::any_of(hierarchy.support, [&](const auto &staff) {
               return staff.command == sender && staff.duty == SupportDuty::Adjutant &&
                      StaffOfficer(world, staff);
           });
}

bool HasLivingStaffAdjutant(const World &world, NodeId army) {
    return std::ranges::any_of(world.command_state->hierarchy.support, [&](const auto &staff) {
        const auto *record = staff.command == army && staff.duty == SupportDuty::Adjutant
                                 ? StaffOfficer(world, staff) : nullptr;
        const auto *unit = record ? FindUnit(world, record->unit) : nullptr;
        return unit && unit->alive;
    });
}

float RecruitedAdjutantSpeed(float original_speed) {
    return std::min(original_speed, 6.4f);
}

std::optional<ArmyAdjutantRoster> InspectArmyAdjutants(const World &world, UnitId general) {
    const auto *army = ArmyOfGeneral(world, general);
    if (!army)
        return {};
    const auto &state = *world.command_state;
    const auto post = FindUnit(world, general)->pose;
    ArmyAdjutantRoster roster;
    size_t index = 0;
    for (const auto &staff : state.hierarchy.support) {
        const auto *officer = staff.command == army->id && staff.duty == SupportDuty::Adjutant
            ? StaffOfficer(world, staff) : nullptr;
        if (!officer)
            continue;
        const auto *rider = FindUnit(world, officer->unit);
        const size_t station = index++;
        if (!rider || !rider->alive) {
            ++roster.lost;
            continue;
        }
        const auto original = std::ranges::lower_bound(world.scenario.units, rider->id, {}, &UnitSpec::id);
        if (original != world.scenario.units.end() && original->id == rider->id && original->regiment)
            ++roster.recruited;
        const bool delivering = std::ranges::any_of(state.communications.messages, [&](const auto &message) {
            return message.status == DeliveryStatus::InTransit && message.courier == rider->id;
        });
        if (delivering)
            ++roster.delivering;
        else if (Distance(rider->pose.position, StaffHome(world, post, staff.duty, station)) <= StationReach)
            ++roster.ready;
        else
            ++roster.coming_to_staff;
    }
    roster.donor = NearestAdjutantDonor(world, *army, post.position).regiment;
    return roster;
}

Status RecruitArmyAdjutant(World &world, UnitId general, const NavigationService &navigation) {
    const auto *army = general == world.controlled ? ArmyOfGeneral(world, general) : nullptr;
    if (!army || world.officers.back().id.value == UINT64_MAX)
        return Status::InvalidInput;
    const auto selection = NearestAdjutantDonor(world, *army, FindUnit(world, general)->pose.position, &navigation);
    if (!selection.rider)
        return Status::NoPath;
    auto &source = *FindRegiment(world, selection.regiment);
    auto &rider = *FindUnit(world, selection.rider);
    const OfficerId new_officer{world.officers.back().id.value + 1};
    std::erase(source.units, rider.id);
    --source.initial_count;
    if (source.discipline_window_count)
        --source.discipline_window_count;
    source.panic_loss_count = std::min(source.panic_loss_count, source.initial_count);
    rider.regiment = {};
    rider.independent_team = army->team;
    rider.speed = RecruitedAdjutantSpeed(rider.speed);
    rider.slot = rider.pose;
    rider.slot_index = 0;
    rider.skirmisher = rider.skirmisher_returning = rider.dagger_drawn = rider.bypassing = false;
    rider.contact_travel = {};
    rider.rout_waypoint = 0;
    world.officers.push_back({new_officer, rider.id, ArmyStaffOfficerRole});
    world.command_state->hierarchy.support.push_back({new_officer, army->id, SupportDuty::Adjutant});
    world.events.push_back({{world.next_event_id++}, world.tick + 1, EventKind::DecisionTrace,
        general, rider.id, source.id, 0.f, std::string(ArmyAdjutantRecruitedReason)});
    return Status::Ok;
}

bool IsArmyStaffTarget(const World &world, const UnitState &unit) {
    if (!world.command_state || unit.regiment)
        return false;
    return std::ranges::any_of(world.command_state->hierarchy.support, [&](const auto &staff) {
        if (!IsArmyStaffDuty(staff.duty))
            return false;
        const auto *officer = StaffOfficer(world, staff);
        return officer && (officer->unit == unit.id || Commander(world, staff.command) == &unit);
    });
}

Pose ArmyStaffStation(Pose commander, SupportDuty duty, size_t index) {
    const float side = index % 2 == 0 ? -1.f : 1.f;
    const float row = float(index / 2);
    if (duty == SupportDuty::StandardBearer) {
        commander.position = commander.position - Forward(commander.yaw) * 1.3f +
                             Right(commander.yaw) * 2.1f;
        return commander;
    }
    const float ahead = duty == SupportDuty::Bodyguard ? 1.6f - row * 2.6f : -2.5f - row * 1.8f;
    const float aside = duty == SupportDuty::Bodyguard ? side * 1.3f : side * 1.2f;
    commander.position = commander.position + Forward(commander.yaw) * ahead + Right(commander.yaw) * aside;
    return commander;
}

void AdvanceArmyStaff(World &world, const NavigationService &navigation) {
    AdvanceArmyCommanders(world, navigation);
    auto &state = *world.command_state;
    std::vector<StaffRider> riders;
    std::map<NodeId, std::vector<std::pair<OfficerId, UnitState *>>> guards;
    for (const auto &assignment : state.hierarchy.support) {
        const auto *record = IsArmyStaffDuty(assignment.duty) ? StaffOfficer(world, assignment) : nullptr;
        auto *unit = record ? FindUnit(world, record->unit) : nullptr;
        if (!unit || !unit->alive || unit->control == ControlMode::PlayerControlled)
            continue;
        if (assignment.duty == SupportDuty::Bodyguard) {
            guards[assignment.command].emplace_back(record->id, unit);
            continue;
        }
        const auto *general = Commander(world, assignment.command);
        std::optional<Vec3> home;
        if (general) {
            const auto index = std::ranges::count_if(state.hierarchy.support, [&](const auto &other) {
                return other.command == assignment.command && other.duty == assignment.duty &&
                       other.officer < assignment.officer && StaffOfficer(world, other);
            });
            home = StaffHome(world, general->pose, assignment.duty, size_t(index));
        }
        riders.push_back({unit, assignment.command, assignment.duty, home});
    }
    for (auto &[army, escort] : guards)
        ScreenGeneral(world, navigation, army, escort);

    std::vector<MessageEnvelope *> waiting;
    const auto advance = [&](MessageEnvelope &message, StaffRider &rider) {
        rider.carrying = true;
        const auto *recipient = Commander(world, message.recipient);
        if (!recipient) {
            message.status = DeliveryStatus::RecipientUnavailable;
            message.delivery_tick = world.tick;
            return;
        }
        const auto goal = recipient->pose.position;
        const auto arrived = [&] {
            const auto position = rider.unit->pose.position;
            return Distance(position, goal) <= DeliveryReach && Clear(world, position, goal);
        };
        if (!arrived() && !Ride(world, *rider.unit, goal, navigation)) {
            message.status = DeliveryStatus::Lost;
            message.delivery_tick = world.tick;
            return;
        }
        message.delivery_tick = arrived() ? std::max(world.tick, detail::Later(message.created_tick, 1))
                                          : detail::Later(world.tick, 1);
    };
    for (auto &message : state.communications.messages) {
        if (message.channel != DeliveryChannel::Courier ||
            (message.status != DeliveryStatus::Queued && message.status != DeliveryStatus::InTransit) ||
            !UsesStaffCourier(world, message.sender, message.recipient))
            continue;
        if (message.expiry_tick && *message.expiry_tick <= world.tick) {
            message.status = DeliveryStatus::Expired;
            message.delivery_tick = world.tick;
        } else if (message.status == DeliveryStatus::Queued && !message.courier) {
            if (!Commander(world, message.recipient)) {
                message.status = DeliveryStatus::RecipientUnavailable;
                message.delivery_tick = world.tick;
            } else
                waiting.push_back(&message);
        } else {
            const auto rider = std::ranges::find_if(riders, [&](const auto &candidate) {
                return candidate.unit->id == message.courier && candidate.duty == SupportDuty::Adjutant;
            });
            if (rider == riders.end() || rider->carrying) {
                message.status = DeliveryStatus::Lost;
                message.delivery_tick = world.tick;
            } else
                advance(message, *rider);
        }
    }
    std::ranges::sort(waiting, [](const auto *a, const auto *b) {
        return Priority(*a) != Priority(*b) ? Priority(*a) > Priority(*b) : a->id < b->id;
    });
    for (auto *message : waiting) {
        bool available_army = false;
        for (auto &rider : riders) {
            if (rider.army != message->sender || rider.duty != SupportDuty::Adjutant || !rider.home)
                continue;
            available_army = true;
            if (rider.carrying || Distance(rider.unit->pose.position, *rider.home) > StationReach)
                continue;
            message->courier = rider.unit->id;
            message->status = DeliveryStatus::InTransit;
            rider.unit->slot = rider.unit->pose;
            advance(*message, rider);
            break;
        }
        if (!available_army) {
            message->status = DeliveryStatus::Lost;
            message->delivery_tick = world.tick;
        }
    }
    for (const auto &rider : riders)
        if (!rider.carrying && rider.home)
            Ride(world, *rider.unit, *rider.home, navigation);
}

const UnitState *BodyguardForProjectile(const World &world, const UnitState &attacker,
                                       const UnitState &commander) {
    if (commander.regiment || !world.command_state ||
        UnitTeam(world, attacker) == UnitTeam(world, commander))
        return nullptr;
    const auto &hierarchy = world.command_state->hierarchy;
    const auto origin = commander.pose.position;
    const auto threat = attacker.pose.position - origin;
    const UnitState *guard = nullptr;
    float nearest = 3.4f;
    for (const auto &staff : hierarchy.support) {
        const auto *record = staff.duty == SupportDuty::Bodyguard ? StaffOfficer(world, staff) : nullptr;
        const auto *escort = record ? FindUnit(world, record->unit) : nullptr;
        if (!escort || !escort->alive)
            continue;
        const auto *leader = Commander(world, staff.command);
        const auto offset = escort->pose.position - origin;
        const auto distance = Length(offset);
        if (leader == &commander && distance < nearest && Dot(threat, offset) > 0.f &&
            Clear(world, escort->pose.position, origin)) {
            guard = escort;
            nearest = distance;
        }
    }
    return guard;
}
} // namespace battle::command
