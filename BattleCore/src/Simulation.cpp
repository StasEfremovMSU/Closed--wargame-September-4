#include "Heroism.h"
#include "battle/Simulation.h"
#include "battle/PersonalContribution.h"
#include "battle/Combat.h"
#include "CombatGeometry.h"
#include "battle/Control.h"
#include "battle/Formation.h"
#include "battle/Officers.h"
#include "ArmyStaff.h"
#include "ArtillerySupply.h"
#include "BookTerrainNavigation.h"
#include "LocalMelee.h"
#include "PersonalCombatRules.h"
#include "OfficerOrderRules.h"
#include "OrderArbitration.h"
#include "MagicRules.h"
#include "RegimentDiscipline.h"
#include "RegimentStandardRules.h"
#include "OfficerPresence.h"
#include "FieldCombat.h"
#include "Fortress.h"
#include "battle/FortressSiege.h"
#include "battle/FortressEquipment.h"
#include "battle/MagicCircle.h"
#include "battle/command/CommandAudit.h"
#include <chrono>
#include <limits>
#include <map>
namespace battle {
namespace {
bool IsLightFieldPiece(const UnitState &unit) {
    return unit.platform == BattlePlatform::FieldGun && unit.field_gun_class == FieldGunClass::Light;
}

bool CanDescendPegasi(const World &world, const RegimentState &regiment, float level) {
    const auto size = Footprint(regiment);
    auto landing = regiment.pose;
    landing.position.z = level;
    for (const auto &other : world.regiments) {
        if (other.id == regiment.id || other.units.empty() ||
            std::abs(other.pose.position.z - level) > 2.5f)
            continue;
        if (RectanglesOverlap(landing, size, other.pose, Footprint(other)))
            return false;
    }
    return FormationTerrainFits(world, landing, size) &&
        (!world.scenario.hill || HillSegmentPassable(*world.scenario.hill, landing.position,
                                                    landing.position, UnitTroop::Mounted));
}

void SetPegasusAltitude(const World &world, RegimentState &regiment, FlightAltitude level) {
    if (level != regiment.flight_altitude) {
        regiment.flight_altitude = level;
        regiment.march_lane.reset();
        ResetRegimentDecision(world, regiment);
    }
}

void AdvancePegasusFlight(World &world) {
    for (auto &regiment : world.regiments) {
        if (!regiment.flight_capable || regiment.units.empty())
            continue;
        const auto &lead = *FindUnit(world, regiment.units.front());
        const bool controlled_dragon = lead.dragon_body_wound_limit && lead.id == world.controlled;
        if (lead.dragon_wounds.wings == 2) {
            SetPegasusAltitude(world, regiment, FlightAltitude::Ground);
        } else if (!controlled_dragon && !regiment.manual_flight_control && !IsDeploying(world, regiment)) {
            const bool breath_flyer = regiment.autonomous_single_figure &&
                lead.ranged_weapon == RangedWeapon::Arcane && lead.ranged_attack;
            const bool has_breath = breath_flyer && lead.ammunition_remaining > 0;
            float nearest = std::numeric_limits<float>::max();
            const RegimentState *nearest_enemy = nullptr;
            for (const auto &other : world.regiments) {
                if (other.team == regiment.team || other.units.empty())
                    continue;
                const auto offset = other.pose.position - regiment.pose.position;
                const float gap = std::hypot(offset.x, offset.y);
                if (gap < nearest) {
                    nearest = gap;
                    nearest_enemy = &other;
                }
            }
            const bool mounted_archery = IsMountedArchery(lead);
            const float approach = has_breath ? lead.ranged_attack->range + 3.f :
                mounted_archery ? .9f * BaseProjectileRange(lead) : 17.f;
            const float threshold = regiment.flight_altitude == FlightAltitude::High ? approach : approach + 7.f;
            const bool pegasus_melee = UsesPegasusMelee(world, regiment);
            auto altitude = regiment.panic || nearest > threshold ? FlightAltitude::High
                : has_breath || mounted_archery || pegasus_melee ? FlightAltitude::Low : FlightAltitude::Ground;
            const bool active = regiment.order && regiment.order->status == OrderStatus::Active;
            const auto *enemy = active && IsAttacking(regiment.order->type) && regiment.order->target_regiment
                ? FindRegiment(world, regiment.order->target_regiment) : nearest_enemy;
            if (pegasus_melee && !regiment.panic && enemy && (!active || IsAttacking(regiment.order->type))) {
                if (const auto landing = PegasusRearLanding(world, regiment, *enemy)) {
                    const auto from_enemy = regiment.pose.position - enemy->pose.position;
                    const bool behind = Dot(from_enemy, Forward(enemy->pose.yaw)) < -1.f;
                    const auto to_landing = landing->position - regiment.pose.position;
                    const bool reached = std::hypot(to_landing.x, to_landing.y) <= .25f &&
                        std::abs(std::remainder(regiment.pose.yaw - landing->yaw, 2.f * Pi)) <= .08f;
                    const bool landed = regiment.pose.position.z == 0.f && behind;
                    const bool landing_in_progress = regiment.flight_altitude == FlightAltitude::Ground && behind;
                    altitude = reached || landed || landing_in_progress ? FlightAltitude::Ground : FlightAltitude::High;
                }
            }
            SetPegasusAltitude(world, regiment, altitude);
        }
        float &height = regiment.pose.position.z;
        const float target = FlightHeight(regiment.flight_altitude);
        if (target == height || (target < height && !CanDescendPegasi(world, regiment, target)))
            continue;
        const float previous = height;
        const float vertical_step = .18f * DragonFlightSpeedScale(lead);
        height += std::clamp(target - height, -vertical_step, vertical_step);
        if ((previous >= 5.f) != (height >= 5.f)) {
            regiment.route.clear();
            regiment.waypoint = 0;
            regiment.march_lane.reset();
            regiment.decision_tick = 0;
        }
        for (auto &slot : regiment.slots)
            slot.position.z = height;
        for (const auto id : regiment.units) {
            auto &unit = *FindUnit(world, id);
            unit.pose.position.z = height;
            unit.slot.position.z = height;
        }
        if (controlled_dragon && previous > 0.f && height == 0.f)
            RecordHeroLanding(world, lead);
    }
}

void SetBatteryDeployment(World &world, RegimentState &battery, bool deploy) {
    if (battery.battery_limbered && deploy) {
        const auto ready = std::min(world.tick, UINT64_MAX - LightFieldGunDeployTicks) + LightFieldGunDeployTicks;
        for (const auto id : battery.units) {
            auto &unit = *FindUnit(world, id);
            if (IsLightFieldPiece(unit))
                unit.field_gun_deploy_until = std::max(unit.field_gun_deploy_until, ready);
        }
    }
    battery.battery_limbered = !deploy;
}

Status ApplyFireInstruction(World &w, const Command &packet, std::optional<command::IssueRevision> revision) {
    auto *regiment = FindRegiment(w, packet.regiment);
    if (!regiment || regiment->units.empty())
        return Status::NotFound;
    if (packet.unit != w.controlled ||
        (!w.scenario.rules.local_player_signals && !CanCommandRegiment(w, packet.unit, packet.regiment)))
        return Status::Conflict;
    if (regiment->wall_detachment && packet.kind == CommandKind::SetRegimentBatteryDeployed)
        return Status::Conflict;
    if (packet.kind == CommandKind::SetRegimentBatteryDeployed) {
        const bool has_light = std::ranges::any_of(regiment->units, [&](UnitId id) {
            return IsLightFieldPiece(*FindUnit(w, id));
        });
        const bool has_heavy = std::ranges::any_of(regiment->units, [&](UnitId id) {
            const auto &unit = *FindUnit(w, id);
            return unit.platform == BattlePlatform::FieldGun && !IsLightFieldPiece(unit);
        });
        if (!has_light || has_heavy)
            return Status::Conflict;
        SetBatteryDeployment(w, *regiment, packet.battery_deployed);
        return Status::Ok;
    }
    if (packet.kind == CommandKind::ResumeRegimentInitiative) {
        std::erase_if(w.pending_orders, [&](const Order &order) {
            return order.recipient == regiment->id && order.player_direct &&
                (!revision || order.player_revision <= revision);
        });
        if (regiment->order && regiment->order->player_direct)
            regiment->order->status = OrderStatus::Cancelled;
        regiment->fire_directive = {};
        regiment->siege_target = 0;
        regiment->fire_discipline = FireDiscipline::AtWill;
        regiment->manual_fire_control = false;
        regiment->manual_flight_control = false;
        SetBatteryDeployment(w, *regiment, true);
        if (regiment->following_officer || (regiment->order && regiment->order->player_direct)) {
            ClearRegimentFollowing(w, regiment->following_officer);
            regiment->route.clear();
            regiment->waypoint = 0;
            regiment->march_lane.reset();
        }
        ResetRegimentDecision(w, *regiment);
        return Status::Ok;
    }

    const auto &directive = packet.fire_directive;
    if (IsFireDesignation(directive.mode)) {
        if (regiment->order && regiment->order->status == OrderStatus::Active &&
            regiment->order->priority > PlayerOrderPriority)
            return Status::Conflict;
        Vec3 aim = directive.point;
        if (directive.mode == RegimentFireMode::TargetArea) {
            if (std::ranges::none_of(regiment->units, [&](UnitId id) {
                    return FindUnit(w, id)->platform == BattlePlatform::FieldGun;
                }))
                return Status::InvalidInput;
        } else {
            const auto *target = FindRegiment(w, directive.target);
            if (!target || target->units.empty() || target->team == regiment->team)
                return Status::NotFound;
            aim = target->pose.position;
            if (directive.mode == RegimentFireMode::TargetScreen) {
                Vec3 sum{};
                unsigned files = 0;
                for (const auto id : target->units) {
                    if (const auto *unit = FindUnit(w, id); unit && unit->alive && unit->skirmisher) {
                        sum = sum + unit->pose.position;
                        ++files;
                    }
                }
                if (!files)
                    return Status::NotFound;
                aim = sum * (1.f / float(files));
            }
        }
        const auto issuer = std::ranges::find(w.officers, packet.unit, &OfficerSpec::unit);
        if (issuer == w.officers.end())
            return Status::Conflict;
        Order hold;
        hold.issuer = issuer->id;
        hold.recipient = regiment->id;
        hold.type = OrderType::HoldLine;
        hold.priority = PlayerOrderPriority;
        hold.created_tick = hold.delivery_tick = w.tick;
        hold.point = regiment->pose.position;
        hold.facing = regiment->pose.yaw;
        if (directive.mode != RegimentFireMode::TargetArea) {
            const auto delta = aim - regiment->pose.position;
            const float distance = std::hypot(delta.x, delta.y);
            // Use the bearing received with the order. The regiment keeps this post even
            // if the contact later moves around the line or disappears behind cover.
            if (distance > .01f && Dot(Forward(regiment->pose.yaw), delta) < .70710678f * distance)
                hold.facing = std::atan2(delta.y, delta.x);
        }
        hold.player_direct = true;
        const auto status = SubmitOrder(w, hold);
        if (status != Status::Ok)
            return status;
        const auto standing_order = w.pending_orders.back().id;
        std::erase_if(w.pending_orders, [&](const Order &order) {
            return order.recipient == regiment->id && order.player_direct && order.id != standing_order;
        });
        ClearRegimentFollowing(w, regiment->following_officer);
        regiment->route.clear();
        regiment->waypoint = 0;
        regiment->march_lane.reset();
        regiment->fire_directive = directive;
        regiment->siege_target = 0;
        if (regiment->fire_discipline == FireDiscipline::Cease)
            regiment->fire_discipline = FireDiscipline::AtWill;
    } else {
        switch (directive.mode) {
        case RegimentFireMode::AtWill: regiment->fire_discipline = FireDiscipline::AtWill; break;
        case RegimentFireMode::Conserve: regiment->fire_discipline = FireDiscipline::Conserve; break;
        case RegimentFireMode::Cease: regiment->fire_discipline = FireDiscipline::Cease; break;
        case RegimentFireMode::ClearTarget:
            regiment->fire_directive = {};
            regiment->siege_target = 0;
            break;
        default: break;
        }
    }
    regiment->manual_fire_control = true;
    return Status::Ok;
}
} // namespace

static Result<TickResult> StepImpl(World &w, std::span<const CommandEnvelope> input,
                                   const SimulationOptions &o, const NavigationService &base_navigation,
                                   StepProfile *profile, PersonalContribution *contribution) {
    BookTerrainNavigation book_navigation(w,base_navigation);
    const NavigationService &nav = book_navigation.Active() ? book_navigation : base_navigation;
    if (profile)
        *profile = {};
    using Clock = std::chrono::steady_clock;
    auto previous = profile ? Clock::now() : Clock::time_point{};
    auto mark = [&](double StepProfile::*member) {
        if (profile) {
            auto now = Clock::now();
            profile->*member = std::chrono::duration<double, std::milli>(now - previous).count();
            previous = now;
        }
    };
    if (o.tick_ms != 50 || o.worker_count == 0)
        return {Status::InvalidInput,
                {},
                {{"step", 0, "tick_ms must be 50 and worker_count positive"}}};
    auto seen = [&](uint64_t sequence) {
        return std::binary_search(w.accepted_sequences.begin(), w.accepted_sequences.end(),
                                  sequence);
    };
    std::map<std::pair<Tick, uint64_t>, unsigned> movement_sources;
    auto inspect = [&](const CommandEnvelope &e) {
        auto kind = e.command.kind;
        if (kind == CommandKind::MoveControlledUnit || kind == CommandKind::FaceControlledUnit ||
            kind == CommandKind::JumpControlledUnit ||
            kind == CommandKind::ParryControlledUnit || kind == CommandKind::UseFortressLadder ||
            IsPersonalCombatMotion(e.command))
            movement_sources[{e.tick, e.command.unit.value}] |= 1;
        if (kind == CommandKind::ExternalPoseSample)
            movement_sources[{e.tick, e.command.unit.value}] |= 2;
    };
    for (const auto &e : w.commands)
        inspect(e);
    for (const auto &e : input) {
        if (seen(e.sequence))
            continue;
        if (!e.sequence || !Finite(e.command.pose) || !Finite(e.command.velocity) ||
            !ValidOrderShape(e.command.order) || e.command.order.player_revision || e.tick < w.tick ||
            uint8_t(e.command.kind) > uint8_t(CommandKind::PickUpStandard) ||
            !ValidPersonalCombatCommand(e.command) || !ValidOfficerOrderCommand(e.command) ||
            !ValidStandardPickupCommand(e.command) ||
            (e.command.kind == CommandKind::SetFlightAltitude && e.command.flight_altitude > FlightAltitude::High) ||
            (e.command.kind == CommandKind::CastSpell && !FindSpellSpec(e.command.spell)) ||
            (e.command.kind == CommandKind::SetRegimentFireDirective &&
             !ValidFireDirective(e.command.fire_directive)) ||
            e.command.formation.shape > FormationShape::Avalanche ||
            !ValidSlotStagger(e.command.formation.slot_stagger) ||
            (e.command.kind == CommandKind::SetRankPriority &&
             e.command.rank_priority > RankPriority::MeleeFront) ||
            (e.command.kind == CommandKind::SetRegimentFollowing &&
             e.command.follow_position > RegimentFollowPosition::RearRank) ||
            (e.command.kind == CommandKind::IssueCommandTask &&
             !command::ValidTaskRequest(e.command.command_task)) ||
            (e.command.kind == CommandKind::ExternalPoseSample && e.command.sample_tick != e.tick))
            return {Status::InvalidInput, {}, {{"commands", 0, "invalid command packet"}}};
        inspect(e);
    }
    for (auto &entry : movement_sources)
        if (entry.second == 3)
            return {
                Status::Conflict, {}, {{"commands", 0, "local and external movement conflict"}}};
    std::vector<std::pair<UnitId, Pose>> siege_before_movement;
    for (const auto &unit : w.units)
        if (unit.alive && IsSiegeEngine(unit.platform))
            siege_before_movement.emplace_back(unit.id, unit.pose);
    w.events.clear();
    for (auto e : input) {
        auto i =
            std::lower_bound(w.accepted_sequences.begin(), w.accepted_sequences.end(), e.sequence);
        if (i != w.accepted_sequences.end() && *i == e.sequence)
            continue;
        w.accepted_sequences.insert(i, e.sequence);
        w.commands.push_back(e);
    }
    std::sort(w.commands.begin(), w.commands.end(), [](auto &a, auto &b) {
        return a.tick != b.tick ? a.tick < b.tick : a.sequence < b.sequence;
    });
    std::vector<CommandEnvelope> future;
    std::vector<UnitId> requested_casts;
    std::optional<Command> field_gun_shot;
    const bool local_signals = w.scenario.rules.local_player_signals;
    const auto reject_signal = [&](LocalSignalStatus status, UnitId source, RegimentId regiment) {
        if (status == LocalSignalStatus::Ready)
            return false;
        w.events.push_back({EventId{w.next_event_id++}, w.tick, EventKind::CommandRejected, source,
                            {}, regiment, 0, std::string(LocalSignalRejectionReason(status))});
        return true;
    };
    for (const auto &e : w.commands) {
        if (e.tick > w.tick) {
            future.push_back(e);
            continue;
        }
        Status status = Status::NotFound;
        const auto &packet = e.command;
        const auto revision = w.scenario.rules.tactical_command
            ? std::optional(command::IssueRevision{e.tick, e.sequence}) : std::nullopt;
        if (revision && command::detail::WaitsForSafeRegimentTransition(packet)) {
            if (const auto *regiment = FindRegiment(w, packet.regiment)) {
                if (e.tick < w.tick && ((regiment->personal_order &&
                    regiment->personal_order->revision > *revision) ||
                    std::ranges::any_of(w.pending_orders, [&](const auto &order) {
                        return order.recipient == regiment->id && order.player_revision > revision &&
                            order.delivery_tick <= w.tick && (!order.expiry_tick || order.expiry_tick > w.tick);
                    })))
                    continue;
                if (InUnsafeOrderTransition(w, *regiment)) {
                    const bool signal = local_signals && (packet.follow_enabled ||
                        packet.kind == CommandKind::ResumeRegimentInitiative);
                    if (signal && reject_signal(AssessLocalSignal(w, packet.unit, packet.regiment).status,
                                                packet.unit, packet.regiment))
                        continue;
                    const bool authorized = packet.unit && packet.unit == w.controlled && (signal ||
                        regiment->following_officer == packet.unit || CanCommandRegiment(w, packet.unit, packet.regiment));
                    if (authorized) {
                        // Keep the original issue revision across the wait and any save/restore.
                        std::erase_if(future, [&](const auto &waiting) {
                            return waiting.command.regiment == packet.regiment && waiting.tick <= w.tick &&
                                command::detail::WaitsForSafeRegimentTransition(waiting.command);
                        });
                        future.push_back(e);
                    } else {
                        w.events.push_back({{w.next_event_id++}, w.tick, EventKind::CommandRejected,
                            packet.unit, {}, packet.regiment, 0.f, "unavailable or invalid command target"});
                    }
                    continue;
                }
            }
        }
        if (packet.kind == CommandKind::OfficerOrder) {
            ApplyOfficerOrder(w, packet, nav, revision);
            continue;
        }
        const bool regiment_instruction = packet.kind == CommandKind::ReformRegiment ||
            packet.kind == CommandKind::SetSkirmishers || packet.kind == CommandKind::SetRankPriority;
        if (local_signals && packet.unit && regiment_instruction &&
            reject_signal(AssessLocalSignal(w, packet.unit, packet.regiment).status,
                          packet.unit, packet.regiment))
            continue;
        if (packet.kind == CommandKind::PickUpStandard) {
            status = PickUpRegimentStandard(w, packet);
        } else if (packet.kind == CommandKind::IssueOrder) {
            auto order = packet.order;
            const bool personal = local_signals &&
                (packet.unit || order.priority == PlayerOrderPriority || order.player_direct);
            UnitId source = packet.unit;
            order.player_direct = false;
            order.player_revision.reset();
            if (personal || (order.priority == PlayerOrderPriority && w.controlled)) {
                const auto issuer = std::ranges::find(w.officers, order.issuer, &OfficerSpec::id);
                if (personal) {
                    if (!source && issuer != w.officers.end())
                        source = issuer->unit;
                    const auto signal = issuer != w.officers.end() && issuer->unit == source
                        ? AssessLocalSignal(w, source, order.recipient).status : LocalSignalStatus::NoOfficer;
                    if (reject_signal(signal, source, order.recipient))
                        continue;
                    order.player_direct = true;
                } else
                    order.player_direct = issuer != w.officers.end() && issuer->unit == w.controlled &&
                                          CanCommandRegiment(w, w.controlled, order.recipient);
            }
            const auto *recipient_regiment = FindRegiment(w,order.recipient);
            const auto issuer_spec = std::ranges::find(w.officers,order.issuer,&OfficerSpec::id);
            const auto *issuer_unit = issuer_spec == w.officers.end() ? nullptr : FindUnit(w,issuer_spec->unit);
            if (order.player_direct)
                order.player_revision = revision;
            if (recipient_regiment && (MagicModifiers(w,recipient_regiment->id).flags & 512) &&
                (!issuer_unit || issuer_unit->regiment != recipient_regiment->id))
                status = Status::Conflict;
            else {
                ApplyPersonalOrderResponse(w, order);
                status = SubmitOrder(w, order);
            }
            if (personal && !revision && status == Status::Ok) {
                auto *recipient = FindRegiment(w, order.recipient);
                CancelOfficerOrder(w, *recipient);
                if (recipient->following_officer == source) {
                    Command stop;
                    stop.kind = CommandKind::SetRegimentFollowing;
                    stop.unit = source;
                    stop.regiment = order.recipient;
                    ApplyControlCommand(w, stop);
                }
            }
        } else if (e.command.kind == CommandKind::ReformRegiment) {
            if (local_signals && packet.unit) {
                const auto &regiment = *FindRegiment(w, packet.regiment);
                if (regiment.panic || regiment.melee_engaged || IsDeploying(w, regiment) ||
                    !CanReformRegimentHere(w, regiment, packet.formation)) {
                    w.events.push_back({EventId{w.next_event_id++}, w.tick, EventKind::CommandRejected,
                                        packet.unit, {}, packet.regiment, 0, std::string(PlayerReformBlockedReason)});
                    continue;
                }
            }
            auto *regiment = FindRegiment(w, packet.regiment);
            // Keeping the automatic column makes its current layout explicit.
            // There is no need to reassign soldiers already in those files.
            const bool keep_column = regiment && regiment->march_corridor && regiment->formation == packet.formation;
            status = keep_column ? Status::Ok : ReformRegiment(w, packet.regiment, packet.formation);
            if (status == Status::Ok) {
                if (keep_column && regiment->march_corridor->forming)
                    regiment->march_corridor->deploy_columns = regiment->formation.columns;
                else
                    regiment->march_corridor.reset();
                if (UsesLinearInfantry(w, *regiment)) {
                    regiment->manual_frontage = true;
                    regiment->decision_tick = 0;
                    regiment->route.clear();
                    regiment->waypoint = 0;
                }
            }
        } else if (e.command.kind == CommandKind::SetSkirmishers)
            status = SetSkirmishers(w, e.command.regiment, e.command.skirmishers_enabled);
        else if (e.command.kind == CommandKind::SetRankPriority)
            status = SetRegimentRankPriority(w, e.command.regiment, e.command.rank_priority);
        else if (e.command.kind == CommandKind::SetStationaryThreatFacing) {
            if (w.scenario.rules.stationary_threat_facing != e.command.stationary_threat_facing) {
                w.scenario.rules.stationary_threat_facing = e.command.stationary_threat_facing;
                for (auto &regiment : w.regiments)
                    if (IsHolding(regiment.ai_action) && !regiment.following_officer)
                        regiment.decision_tick = 0;
            }
            status = Status::Ok;
        } else if (packet.kind == CommandKind::SetMagicCircleAutomation) {
            w.scenario.rules.manual_power_ring_team = packet.manual_power_ring_team;
            auto &stationary_team = w.scenario.rules.stationary_death_ring_team;
            if (stationary_team != packet.stationary_death_ring_team) {
                for (auto &regiment : w.regiments)
                    if ((stationary_team == regiment.team || packet.stationary_death_ring_team == regiment.team) &&
                        MagicCircleRegimentSchool(w, regiment) == MagicSchool::Grave) {
                        ResetRegimentDecision(w, regiment);
                    }
                stationary_team = packet.stationary_death_ring_team;
            }
            status = Status::Ok;
        } else if (e.command.kind == CommandKind::IssueCommandTask) {
            auto submitted = command::SubmitTask(w, e.command.command_task, revision);
            status =
                submitted.status == command::StubStatus::Ready ? Status::Ok : Status::InvalidInput;
        } else if (e.command.kind == CommandKind::FireFieldGun) {
            if (!field_gun_shot && e.command.unit && e.command.unit == w.controlled && e.command.target) {
                field_gun_shot = e.command;
                status = Status::Ok;
            }
        } else if (e.command.kind == CommandKind::RecruitArmyAdjutant) {
            status = command::RecruitArmyAdjutant(w, e.command.unit, nav);
        } else if (packet.kind == CommandKind::SetFlightAltitude && !packet.regiment && packet.unit) {
            auto *skiff = FindUnit(w, packet.unit);
            if (skiff && skiff->alive && skiff->time_skiff && w.controlled == skiff->id &&
                !IsTimeSuspended(w, skiff->regiment, skiff->id) &&
                packet.flight_altitude != FlightAltitude::Ground) {
                const float height = FlightHeight(packet.flight_altitude);
                const auto blocked = [&](const Obstacle &area) {
                    const auto p = skiff->pose.position;
                    return TerrainBlocksMovement(area) && !FlightClearsTerrain(height, area, w, true) &&
                           p.x + .5f > area.min_x && p.x - .5f < area.max_x &&
                           p.y + .5f > area.min_y && p.y - .5f < area.max_y;
                };
                if (!std::ranges::any_of(w.scenario.obstacles, blocked)) {
                    if (height != skiff->pose.position.z) {
                        skiff->pose.position.z = height;
                        skiff->time_skiff_climb_until = w.tick + 40;
                    }
                    status = Status::Ok;
                }
            }
        } else if (packet.kind == CommandKind::SetFlightAltitude) {
            const auto *controlled = packet.unit == w.controlled ? FindUnit(w, packet.unit) : nullptr;
            const bool dragon = controlled && controlled->alive && controlled->dragon_body_wound_limit &&
                                controlled->regiment == packet.regiment;
            if (!dragon && local_signals && reject_signal(AssessLocalSignal(w, packet.unit, packet.regiment).status,
                                               packet.unit, packet.regiment))
                continue;
            auto *regiment = FindRegiment(w, packet.regiment);
            const bool authorized = dragon || local_signals || (!w.controlled && !packet.unit) ||
                (packet.unit == w.controlled && CanCommandRegiment(w, packet.unit, packet.regiment));
            const bool dragon_can_fly = !dragon || (packet.flight_altitude == FlightAltitude::Ground ||
                (controlled->dragon_wounds.wings < 2 && !IsTimeSuspended(w, controlled->regiment, controlled->id)));
            if (authorized && dragon_can_fly && regiment && regiment->flight_capable && !regiment->units.empty() &&
                (dragon || !regiment->panic)) {
                if (!dragon)
                    regiment->manual_flight_control = true;
                SetPegasusAltitude(w, *regiment, packet.flight_altitude);
                status = Status::Ok;
            } else {
                status = Status::InvalidInput;
            }
        } else if (packet.kind == CommandKind::CastSpell) {
            if (w.scenario.rules.automatic_magic)
                requested_casts.push_back(packet.unit);
            status = StartMagicCast(w, packet);
        } else if (packet.kind == CommandKind::OrderSiegeAttack) {
            if (local_signals && reject_signal(AssessLocalSignal(w, packet.unit, packet.regiment).status,
                                               packet.unit, packet.regiment))
                continue;
            auto *battery = FindRegiment(w, packet.regiment);
            const bool authorized = local_signals || !packet.unit ||
                (packet.unit == w.controlled && CanCommandRegiment(w, packet.unit, packet.regiment));
            if (authorized && battery && IsSiegeAttacker(w, battery->team) && SiegeSegmentIntact(w, packet.siege_segment) &&
                std::ranges::any_of(battery->units, [&](UnitId id) {
                    const auto *engine = FindUnit(w, id);
                    return engine && engine->alive && engine->platform == BattlePlatform::Catapult;
                })) {
                battery->siege_target = packet.siege_segment;
                battery->fire_directive = {};
                battery->manual_fire_control = bool(packet.unit);
                battery->fire_discipline = FireDiscipline::AtWill;
                w.events.push_back({{w.next_event_id++}, w.tick, EventKind::OrderChanged,
                                    packet.unit, {}, packet.regiment, 0.f, "catapult target designated"});
                status = Status::Ok;
            }
        } else if (packet.kind == CommandKind::ClaimSiegeEquipment ||
                   packet.kind == CommandKind::OperateSiegeEquipment) {
            status = HandleFortressEquipmentCommand(w, packet, &nav);
            if (status == Status::NoPath) {
                w.events.push_back({{w.next_event_id++}, w.tick, EventKind::CommandRejected, packet.unit,
                     {}, packet.regiment, 0.f, std::string(FortressPickupFailed)});
                w.events.back().siege_segment = packet.siege_segment;
                continue;
            }
        } else if (packet.kind == CommandKind::ReinforceWall) {
            if (local_signals && reject_signal(AssessLocalSignal(w, packet.unit, packet.regiment).status,
                                               packet.unit, packet.regiment))
                continue;
            const auto count = ReinforceWall(w, packet.regiment);
            w.events.push_back({EventId{w.next_event_id++}, w.tick,
                                count ? EventKind::OrderChanged : EventKind::CommandRejected,
                                packet.unit, {}, packet.regiment, float(count),
                                count ? "wall detachment reinforced" : "no nearby compatible wall vacancies"});
            continue;
        } else if (packet.kind == CommandKind::SetRegimentFireDirective ||
                   packet.kind == CommandKind::ResumeRegimentInitiative ||
                   packet.kind == CommandKind::SetRegimentBatteryDeployed) {
            if (local_signals && reject_signal(AssessLocalSignal(w, packet.unit, packet.regiment).status,
                                               packet.unit, packet.regiment))
                continue;
            status = ApplyFireInstruction(w, packet, revision);
            if (status == Status::Ok) {
                std::string_view reason = "regiment fire order delivered";
                if (packet.kind == CommandKind::ResumeRegimentInitiative)
                    reason = "regiment initiative resumed";
                else if (packet.kind == CommandKind::SetRegimentBatteryDeployed)
                    reason = packet.battery_deployed ? "battery deployment ordered" : "battery limbered";
                w.events.push_back({EventId{w.next_event_id++}, w.tick, EventKind::OrderChanged,
                                    packet.unit, {}, packet.regiment, 0, std::string(reason)});
            }
        } else {
            status = ApplyControlCommand(w, e.command);
            if (local_signals && status != Status::Ok &&
                packet.kind == CommandKind::SetRegimentFollowing && packet.follow_enabled &&
                reject_signal(AssessLocalSignal(w, packet.unit, packet.regiment).status,
                              packet.unit, packet.regiment))
                continue;
        }
        if (status == Status::Ok &&
            (regiment_instruction || packet.kind == CommandKind::SetRegimentFollowing ||
             packet.kind == CommandKind::SetRegimentFireDirective ||
             packet.kind == CommandKind::ResumeRegimentInitiative ||
             packet.kind == CommandKind::SetRegimentBatteryDeployed)) {
            if (auto *r = FindRegiment(w, packet.regiment)) {
                if (packet.kind == CommandKind::SetRegimentFollowing && packet.follow_enabled &&
                    r->following_officer == packet.unit)
                    r->officer_order.started_follow = false;
                CancelOfficerOrder(w, *r);
                if (revision && packet.kind == CommandKind::SetRegimentFollowing &&
                    packet.follow_enabled && r->following_officer == packet.unit)
                    StartPersonalFollow(w, *r, packet.unit, *revision);
                else if (revision && (packet.kind == CommandKind::ResumeRegimentInitiative ||
                    (packet.kind == CommandKind::SetRegimentFollowing && !packet.follow_enabled &&
                     HasPersonalOrder(*r) && r->personal_order->officer == packet.unit)))
                    EndPersonalOrder(w, *r, PersonalOrderEnd::Replaced);
            }
        }
        if (status != Status::Ok)
            w.events.push_back({EventId{w.next_event_id++},
                                w.tick,
                                EventKind::CommandRejected,
                                e.command.unit,
                                {},
                                packet.regiment,
                                0,
                                e.command.kind == CommandKind::RecruitArmyAdjutant
                                    ? std::string(command::ArmyAdjutantUnavailableReason)
                                    : "unavailable or invalid command target"});
    }
    w.commands = std::move(future);
    const UnitId controlled_after_commands = w.controlled;
    AdvanceRegimentStandards(w);
    using command::ExecutionPhase;
    using command::ObserveExecutionPhase;
    ObserveExecutionPhase(w, ExecutionPhase::OfficerOrders, false);
    UpdateOfficerOrders(w);
    ObserveExecutionPhase(w, ExecutionPhase::OfficerOrders, true);
    ObserveExecutionPhase(w, ExecutionPhase::FlightMovement, false);
    AdvancePegasusFlight(w);
    ObserveExecutionPhase(w, ExecutionPhase::FlightMovement, true);
    if (!w.scenario.rules.regiment_tactics)
        UpdateMorale(w);
    ObserveExecutionPhase(w, ExecutionPhase::Command, false);
    auto command = command::UpdateCommand(w, nav, o.group_policy, o.group_order_commitment);
    ObserveExecutionPhase(w, ExecutionPhase::Command, true);
    if (command.status != command::StubStatus::Ready)
        return {Status::InvalidInput, {}, {{"command.runtime", 0, "command update rejected"}}};
    if (contribution)
        contribution->controlled = controlled_after_commands;
    ObserveExecutionPhase(w, ExecutionPhase::FortressPlan, false);
    PlanFortressAssault(w, nav);
    ObserveExecutionPhase(w, ExecutionPhase::FortressPlan, true);
    ObserveExecutionPhase(w, ExecutionPhase::FieldPosture, false);
    UpdateFieldPosture(w);
    ObserveExecutionPhase(w, ExecutionPhase::FieldPosture, true);
    ObserveExecutionPhase(w, ExecutionPhase::Officers, false);
    UpdateOfficers(w, nav);
    ObserveExecutionPhase(w, ExecutionPhase::Officers, true);
    ObserveExecutionPhase(w, ExecutionPhase::OfficerOrders, false);
    UpdateOfficerOrders(w);
    ObserveExecutionPhase(w, ExecutionPhase::OfficerOrders, true);
    if (auto *unit = FindUnit(w, w.controlled); unit && unit->personal_combat != PersonalCombatState{} &&
        !EligibleForPersonalCombat(w, *unit))
        InterruptPersonalCombat(w, *unit);
    mark(&StepProfile::orders_ms);
    std::optional<LocalMelee> contact;
    if (w.scenario.rules.local_melee)
        UpdateSkirmishers(w);
    if (w.scenario.rules.linear_infantry)
        UpdateKneelingFire(w);
    if (w.scenario.rules.local_melee) {
        contact.emplace(w, .05f);
    }
    const auto *rear_rank = ReadyCommandRankRegiment(w);
    std::vector<std::pair<UnitId,Vec3>> before_fire_walls;
    if (book_navigation.HasFireWalls())
        for (const auto &unit : w.units)
            if (unit.alive) before_fire_walls.emplace_back(unit.id,unit.pose.position);
    struct InfantryFigureMove {
        RegimentState *figure;
        UnitState *member;
        Vec3 previous;
    };
    std::vector<InfantryFigureMove> figure_moves;
    for (auto &figure : w.regiments) {
        if (!figure.autonomous_single_figure || figure.flight_capable || figure.units.size() != 1 ||
            (figure.order && figure.order->type != OrderType::AttachToInfantry))
            continue;
        auto *member = FindUnit(w, figure.units.front());
        if (member && IsIndependentMeleeFigure(w, *member) &&
            (AttachedInfantry(figure) || (member->control != ControlMode::PlayerControlled &&
                (figure.waypoint < figure.route.size() || figure.melee_engaged))))
            figure_moves.push_back({&figure, member, member->pose.position});
    }
    ObserveExecutionPhase(w, ExecutionPhase::FormationMovement, false);
    AdvanceFormations(w, .05f, contact ? &*contact : nullptr);
    ObserveExecutionPhase(w, ExecutionPhase::FormationMovement, true);
    ObserveExecutionPhase(w, ExecutionPhase::InfantryAttachment, false);
    for (auto [figure, member, previous] : figure_moves) {
        if (AttachedInfantry(*figure))
            AdvanceInfantryAttachment(w, *figure, .05f, nav, contact ? &*contact : nullptr);
        else
            UpdateInfantryAttachment(w, *figure, *member, previous);
    }
    ObserveExecutionPhase(w, ExecutionPhase::InfantryAttachment, true);
    auto *controlled = FindUnit(w, w.controlled);
    const bool jumping = controlled && controlled->jump_started_tick;
    const bool dodging = controlled && w.tick < controlled->personal_combat.dodge_until;
    const auto controlled_circle = ControlledMagicCircleRegiment(w);
    ObserveExecutionPhase(w, ExecutionPhase::ControlledMovement, false);
    AdvanceControlled(w, .05f, rear_rank, &nav, contact ? &*contact : nullptr);
    ObserveExecutionPhase(w, ExecutionPhase::ControlledMovement, true);
    ObserveExecutionPhase(w, ExecutionPhase::MagicSupport, false);
    AdvanceAutomaticMagicSupport(w, .05f, nav);
    ObserveExecutionPhase(w, ExecutionPhase::MagicSupport, true);
    ObserveExecutionPhase(w, ExecutionPhase::ControlledMovement, false);
    if (contact && !controlled_circle && !dodging) {
        if (controlled && controlled->alive &&
            !FortressDeckMeleePath(w, controlled->pose.position, controlled->pose.position)) {
            const Vec3 destination = controlled->pose.position;
            controlled->pose.position = contact->Constrain(*controlled, destination);
            if (jumping)
                controlled->pose.position.z = destination.z;
        }
    }
    ObserveExecutionPhase(w, ExecutionPhase::ControlledMovement, true);
    ObserveExecutionPhase(w, ExecutionPhase::SiegeEquipment, false);
    AdvanceFortressEquipment(w);
    ObserveExecutionPhase(w, ExecutionPhase::SiegeEquipment, true);
    std::optional<FinalGroundIndex> final_positions;
    ObserveExecutionPhase(w, ExecutionPhase::Shoves, false);
    if (contact)
        contact->ApplyShoves(w);
    ObserveExecutionPhase(w, ExecutionPhase::Shoves, true);
    ObserveExecutionPhase(w, ExecutionPhase::FireWallConstraint, false);
    for (const auto &[id, position_before_movement] : before_fire_walls)
        ConstrainFireWallMovement(w, *FindUnit(w, id), position_before_movement);
    ObserveExecutionPhase(w, ExecutionPhase::FireWallConstraint, true);
    ObserveExecutionPhase(w, ExecutionPhase::GateWatch, false);
    AdvanceFortressGateWatch(w, contact ? &*contact : nullptr);
    ObserveExecutionPhase(w, ExecutionPhase::GateWatch, true);
    ObserveExecutionPhase(w, ExecutionPhase::MeleeRecovery, false);
    if (contact) {
        // Fire-wall crossings may have changed the roster.
        if (before_fire_walls.empty() && w.units.size() >= 2048 &&
            (w.scenario.rules.regiment_tactics || w.scenario.fortress) &&
            std::ranges::any_of(w.units, [&](const UnitState &unit) {
                return unit.alive && ((unit.archer && unit.ready_tick <= w.tick) ||
                    (unit.ranged_attack && unit.ranged_ready_tick <= w.tick)) && HasProjectileAmmunition(w, unit);
            }))
            final_positions.emplace(w, *contact);
        contact->Refresh(w, final_positions ? &*final_positions : nullptr);
        AdvanceOfficerMeleeRecovery(w);
    }
    ObserveExecutionPhase(w, ExecutionPhase::MeleeRecovery, true);
    ObserveExecutionPhase(w, ExecutionPhase::ControlledMovement, false);
    if (controlled && controlled->alive &&
        (controlled->dragon_body_wound_limit || IsIndependentMeleeFigure(w, *controlled))) {
        if (auto *carrier = FindRegiment(w, controlled->regiment)) {
            carrier->pose = controlled->slot = controlled->pose;
            if (!carrier->slots.empty())
                carrier->slots.front() = controlled->pose;
        }
    }
    ObserveExecutionPhase(w, ExecutionPhase::ControlledMovement, true);
    ObserveExecutionPhase(w, ExecutionPhase::ArtillerySupply, false);
    AdvanceArtillerySupply(w, nav);
    ObserveExecutionPhase(w, ExecutionPhase::ArtillerySupply, true);
    mark(&StepProfile::movement_ms);
    std::vector<UnitId> moving_siege;
    for (const auto &[id, pose] : siege_before_movement) {
        auto &unit = *FindUnit(w, id);
        const bool changed_pose = unit.pose != pose;
        if (unit.platform == BattlePlatform::Catapult && unit.kneeling_fire_tick &&
            (changed_pose || unit.kneeling_fire_tick < w.tick))
            unit.kneeling_fire_tick = 0;
        if (changed_pose) {
            moving_siege.push_back(id);
            if (unit.field_gun_class == FieldGunClass::Light && unit.pose.position != pose.position)
                unit.field_gun_deploy_until = std::min(w.tick, UINT64_MAX - LightFieldGunDeployTicks) +
                    LightFieldGunDeployTicks;
        } else if (unit.field_gun_deploy_until <= w.tick) {
            unit.field_gun_deploy_until = 0;
        }
    }
    ObserveExecutionPhase(w, ExecutionPhase::Combat, false);
    std::vector<BattleEvent> attacks;
    BuildCombatEvents(w, attacks, &w.neighbor_checks, contact ? &*contact : nullptr, moving_siege,
                      field_gun_shot ? &*field_gun_shot : nullptr, profile, final_positions ? &*final_positions : nullptr);
    if (w.scenario.rules.linear_infantry)
        PrepareKneelingFire(w, attacks);
    mark(&StepProfile::targeting_ms);
    CommitCombatEvents(w, attacks, contact ? &*contact : nullptr);
    ObserveExecutionPhase(w, ExecutionPhase::Combat, true);
    UpdateOfficerOrders(w);
    for (auto &regiment : w.regiments) {
        if (!regiment.fire_directive.target)
            continue;
        const auto *enemy = FindRegiment(w, regiment.fire_directive.target);
        if (enemy && enemy->units.empty()) {
            regiment.fire_directive = {};
            w.events.push_back({EventId{w.next_event_id++}, w.tick, EventKind::OrderChanged,
                                {}, {}, regiment.id, 0, "designated regiment destroyed"});
        }
    }
    CompleteArtillerySupply(w);
    if (field_gun_shot) {
        const auto *officer = FindUnit(w, field_gun_shot->unit);
        const auto fired = std::ranges::any_of(attacks, [&](const auto &event) {
            if (!officer || event.regiment != officer->regiment || event.target != field_gun_shot->target ||
                (field_gun_shot->order.target_unit && event.source != field_gun_shot->order.target_unit))
                return false;
            return event.reason == FieldGunRoundShotReason || event.reason == FieldGunCanisterReason;
        });
        if (!fired) {
            const auto aim = AssessManualFieldGun(w, field_gun_shot->unit, field_gun_shot->target,
                                                  field_gun_shot->order.target_unit);
            const auto reason = aim.status == ManualFieldGunStatus::ImpossibleShot
                ? FieldGunImpossibleShotReason : FieldGunRejectedReason;
            w.events.push_back({EventId{w.next_event_id++}, w.tick, EventKind::CommandRejected,
                                field_gun_shot->unit, field_gun_shot->target, {}, 0,
                                std::string(reason)});
        }
    }
    if (w.scenario.rules.regiment_tactics || std::ranges::any_of(w.regiments, &RegimentSpec::requires_undead_leadership))
        UpdateRegimentDiscipline(w, contact ? &*contact : nullptr, contribution);
    UpdateMagicEffects(w);
    ResolveMagicCasts(w);
    ExpireTimeReturns(w);
    UpdateAutomaticMagic(w, requested_casts);
    AdvanceFortressGateCapture(w);
    AdvanceHeroism(w);
    ++w.tick;
    UpdateOfficerOrders(w);
    if (auto *unit = FindUnit(w, w.controlled); unit && unit->personal_combat != PersonalCombatState{} &&
        !EligibleForPersonalCombat(w, *unit))
        InterruptPersonalCombat(w, *unit);
    CompleteDeployments(w);
    UpdateMagicCircleFacing(w);
    if (contribution) {
        std::erase_if(contribution->saved_regiments, [&](RegimentId id) {
            const auto *regiment = FindRegiment(w, id);
            return !regiment || regiment->units.empty() || regiment->panic;
        });
    }
    mark(&StepProfile::commit_ms);
    return {Status::Ok, {w.tick, w.events}, {}};
}

Result<TickResult> Step(World &w, std::span<const CommandEnvelope> input,
                        const SimulationOptions &o, const NavigationService &navigation,
                        StepProfile *profile) {
    return StepImpl(w, input, o, navigation, profile, nullptr);
}

Result<TickResult> StepWithPersonalContribution(
    World &w, std::span<const CommandEnvelope> input, const SimulationOptions &o,
    const NavigationService &navigation, PersonalContribution &contribution, StepProfile *profile) {
    contribution.controlled = {};
    contribution.saved_regiments.clear();
    return StepImpl(w, input, o, navigation, profile, &contribution);
}
} // namespace battle
