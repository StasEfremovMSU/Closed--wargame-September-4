#pragma once

#include "battle/Officers.h"
#include "RegimentCampaignField.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <vector>

namespace campaign {

enum class Mission { Attack, Defend, Support, Withdraw, Reserve };
inline constexpr float AssignedObjectiveRadiusM = 1.5f;

inline Mission TaskMission(battle::command::TaskKind kind) {
    using enum battle::command::TaskKind;
    switch (kind) {
    case Attack: case Flank: case Exploit: case MoveToArea: return Mission::Attack;
    case Support: return Mission::Support;
    case Withdraw: case Rally: return Mission::Withdraw;
    case Reserve: return Mission::Reserve;
    default: return Mission::Defend;
    }
}

struct FieldAssignment {
    Mission mission;
    battle::Vec3 objective;
    double radius;
    battle::RegimentId supported;
    bool require_support_presence{};
};

inline FieldAssignment AssignedObjective(const battle::command::CommandTask &task, battle::RegimentId supported) {
    return {TaskMission(task.action), task.intent.objective_position, std::max(1.f, task.intent.objective_radius_m),
            supported, bool(task.intent.target_command)};
}

inline bool FieldTaskSucceeded(const battle::World &world, const battle::RegimentState &own,
                               const FieldAssignment &assignment) {
    if (own.units.empty() || own.panic)
        return false;
    const bool present = Distance(own.pose.position, assignment.objective) <= assignment.radius;
    switch (assignment.mission) {
    case Mission::Attack:
    case Mission::Defend:
        return present && std::ranges::none_of(world.regiments, [&](const auto &other) {
            return own.team != other.team && !other.units.empty() && !other.panic &&
                Distance(other.pose.position, assignment.objective) <= assignment.radius;
        });
    case Mission::Support: {
        const auto *ally = battle::FindRegiment(world, assignment.supported);
        return ally && ally->id != own.id && ally->team == own.team && !ally->units.empty() && !ally->panic &&
            (present || !assignment.require_support_presence) && Distance(own.pose.position, ally->pose.position) <= 18.f;
    }
    case Mission::Withdraw:
        return present && !own.melee_engaged;
    case Mission::Reserve:
        return present && own.units.size() >= (own.initial_count + 1) / 2 &&
            bool(battle::Commander(world, own.id)) && !own.melee_engaged;
    }
    return false;
}

// All fields are in [0, 1]. Higher is better, except for penalty.
struct Metrics {
    double mission_score{}, combat{}, preserve{}, rout{}, support{}, speed{}, penalty{}, brigade{}, army{};
};

struct FieldMetrics {
    float objective_radius_m{};
    std::optional<battle::RegimentId> supported_regiment;
    bool require_support_presence{};
};

struct Readiness {
    double living{}, capability{}, fighting_capability{};
};

inline bool IsRanged(const battle::UnitSpec &unit) {
    return unit.archer || unit.ranged_attack || unit.ranged_weapon != battle::RangedWeapon::None;
}

inline auto RangedRoster(const battle::World &world) {
    std::map<battle::RegimentId, double> roster;
    for (const auto &unit : world.scenario.units)
        if (IsRanged(unit))
            ++roster[unit.regiment];
    return roster;
}

inline Readiness Strength(const battle::World &world, const battle::RegimentState &regiment,
                          double nominal_count, double initial_ranged) {
    const auto clamp = [](double value) { return std::clamp(value, 0., 1.); };
    unsigned living = 0;
    double ranged_stock = 0.;
    for (const auto id : regiment.units) {
        const auto *unit = battle::FindUnit(world, id);
        if (!unit || !unit->alive || unit->control == battle::ControlMode::Dead)
            continue;
        ++living;
        if (IsRanged(*unit)) {
            // Legacy profiles with zero capacity have unlimited ammunition while the shooter lives.
            ranged_stock += unit->ammunition ? clamp(double(unit->ammunition_remaining) / unit->ammunition) : 1.;
        }
    }
    if (!living || nominal_count == 0.)
        return {};
    const bool led = bool(battle::Commander(world, regiment.id));
    const double command = led ? 1. : battle::GetStaffEffects(world, regiment).leadership;
    double capability = .4 * clamp(living / nominal_count) + .2 * clamp(regiment.morale) +
        .15 * clamp(regiment.cohesion) + .1 * (1. - clamp(regiment.fatigue)) + .05 * command;
    capability = initial_ranged > 0. ? capability + .1 * clamp(ranged_stock / initial_ranged) : capability / .9;
    const double readiness = regiment.panic ? capability * .25 : capability;
    return {double(living), clamp(readiness), clamp(capability)};
}

class Tracker {
public:
    Tracker(const battle::World &start, battle::RegimentId own, battle::RegimentId partner,
            battle::RegimentId enemy, Mission mission, battle::Vec3 objective, battle::Tick horizon,
            std::optional<battle::Tick> last_order_change = std::nullopt,
            std::optional<FieldMetrics> field = std::nullopt)
        : own_(own), partner_(partner), enemy_(enemy),
          supported_regiment_(field ? field->supported_regiment.value_or(partner) : partner),
          mission_(mission), objective_(objective),
          horizon_(horizon), start_tick_(start.tick), last_observed_tick_(start.tick),
          last_order_change_(last_order_change), field_metrics_(field.has_value()),
          require_support_presence_(field && field->require_support_presence) {
        if (field) {
            objective_radius_ = std::max(1.f, field->objective_radius_m);
            if (start.command_state) {
                const auto &nodes = start.command_state->hierarchy.nodes;
                const auto node = std::ranges::find(nodes, own_, &battle::command::CommandNode::regiment);
                if (node != nodes.end())
                    field_node_ = node->id;
            }
        } else if (start.scenario.objective && Distance(start.scenario.objective->center, objective) < .1f)
            objective_radius_ = std::max(1.f, start.scenario.objective->radius_m);
        initial_regiments_.reserve(start.regiments.size());
        auto ranged = RangedRoster(start);
        for (const auto &regiment : start.regiments) {
            InitialRegiment initial{regiment.id, regiment.team,
                double(std::max<uint64_t>(regiment.initial_count, regiment.units.size())), ranged[regiment.id]};
            // Units removed from the live roster before a decision still count toward its initial ammunition base.
            const auto strength = Strength(start, regiment, initial.nominal_count, initial.ranged);
            initial.capability = field_metrics_ ? strength.fighting_capability : strength.capability;
            initial_regiments_.push_back(initial);
        }
        if (const auto *own_regiment = battle::FindRegiment(start, own_)) {
            team_ = own_regiment->team;
            last_position_ = own_regiment->pose.position;
            initial_distance_ = Distance(last_position_, objective_);
            if (const auto *target = battle::FindRegiment(start, enemy_))
                initial_separation_ = Distance(last_position_, target->pose.position);
        }
        best_progress_ = progress_at_order_change_ = Sample(start).mission_score;
    }

    // Call once per simulation second. Pass changed_order for a semantic change in the chosen order.
    void Observe(const battle::World &world, bool changed_order = false) {
        if (world.tick == last_observed_tick_ && !changed_order)
            return;
        auto sample = Sample(world);
        if (const auto *own = battle::FindRegiment(world, own_)) {
            const float distance = Distance(last_position_, own->pose.position);
            if (world.tick > last_observed_tick_) {
                ++observed_seconds_;
                const bool making_progress = sample.mission_score > best_progress_ + .01;
                if (making_progress) {
                    best_progress_ = sample.mission_score;
                    last_progress_tick_ = world.tick;
                }
                const bool stalling = world.tick >= std::max(start_tick_, last_progress_tick_) + 5 * Second;
                const bool engaged = own->melee_engaged || std::ranges::any_of(world.attacks,
                    [&](const battle::PendingAttack &attack) {
                        const auto *shooter = battle::FindUnit(world, attack.source);
                        return attack.projectile && shooter && shooter->regiment == own_;
                    });
                const auto assignment = Assignment(world);
                if (sample.mission_score < .7 && stalling && !engaged && !HoldingPost(own, assignment)) {
                    ++stalled_seconds_;
                    if (distance < .2f && NeedsMovement(assignment.mission))
                        ++idle_seconds_;
                }
            }
            if (changed_order) {
                // Revisiting an ineffective order after one policy decision interval counts as churn.
                if (last_order_change_ && world.tick - *last_order_change_ <= 30 * Second &&
                    best_progress_ < progress_at_order_change_ + .03)
                    ++rapid_changes_;
                last_order_change_ = world.tick;
                progress_at_order_change_ = best_progress_;
            }
            last_position_ = own->pose.position;
        }
        last_observed_tick_ = world.tick;
        sample.penalty = Penalty(world, sample);
        if (!at_15_ && Elapsed(world) >= 15 * Second)
            at_15_ = sample;
        if (!at_60_ && Elapsed(world) >= 60 * Second)
            at_60_ = sample;
    }

    Metrics Finish(const battle::World &world) const {
        auto terminal = Sample(world);
        terminal.penalty = Penalty(world, terminal);
        const auto initial = at_15_.value_or(terminal);
        const auto middle = at_60_.value_or(terminal);
        const auto mix = [&](double Metrics::*metric) {
            return Clamp(.2 * (initial.*metric) + .3 * (middle.*metric) + .5 * (terminal.*metric));
        };
        // Missing checkpoints inherit the terminal state. Discount progress by the time at which it was observed.
        const auto speed = [this](double progress, battle::Tick elapsed) {
            return progress * (1. - .8 * Clamp(double(elapsed) / double(horizon_)));
        };
        const auto elapsed = Elapsed(world);
        const double early_progress = speed(initial.mission_score, std::min(elapsed, 15 * Second));
        const double middle_progress = speed(middle.mission_score, std::min(elapsed, 60 * Second));
        const double final_progress = speed(terminal.mission_score, elapsed);
        return {mix(&Metrics::mission_score), mix(&Metrics::combat), mix(&Metrics::preserve),
                mix(&Metrics::rout), mix(&Metrics::support),
                Clamp(.2 * early_progress + .3 * middle_progress + .5 * final_progress),
                mix(&Metrics::penalty), mix(&Metrics::brigade), mix(&Metrics::army)};
    }

    const battle::command::CommandTask *ActiveAssignment(const battle::World &world) const {
        if (!field_node_ || !world.command_state)
            return nullptr;
        const auto *task = field::ActiveTask(field::Runtime(*world.command_state, field_node_), world.tick);
        return task && task->recipient == field_node_ ? task : nullptr;
    }

    bool TaskSucceeded(const battle::World &world) const {
        const auto *own = battle::FindRegiment(world, own_);
        return own && FieldTaskSucceeded(world, *own, Assignment(world));
    }

private:
    static constexpr battle::Tick Second = 20; // BattleCore advances in 50 ms steps.

    struct InitialRegiment {
        battle::RegimentId id;
        int team;
        double nominal_count{}, ranged{}, capability{};
    };

    static double Clamp(double value) { return std::clamp(value, 0., 1.); }

    FieldAssignment Assignment(const battle::World &world) const {
        if (const auto *task = ActiveAssignment(world)) {
            battle::RegimentId supported;
            if (task->action == battle::command::TaskKind::Support) {
                const auto &hierarchy = world.command_state->hierarchy;
                const auto *leaf = battle::command::FindNode(hierarchy, field_node_);
                if (const auto *group = leaf ? battle::command::FindNode(hierarchy, leaf->parent) : nullptr)
                    supported = field::SupportTarget(world, {.leaf = leaf, .group = group, .assignment = task});
            }
            return AssignedObjective(*task, supported);
        }
        return {mission_, objective_, objective_radius_, supported_regiment_, require_support_presence_};
    }

    Metrics Sample(const battle::World &world) const {
        const auto *own = battle::FindRegiment(world, own_);
        const auto assignment = Assignment(world);
        const auto *supported = battle::FindRegiment(world, assignment.supported);
        const auto *enemy = battle::FindRegiment(world, enemy_);
        Readiness own_strength, partner_strength, enemy_strength, supported_strength;
        double initial_enemy = 0., own_nominal = 0., partner_nominal = 0.;
        double friendly_total = 0., friendly_nominal = 0., opposing_total = 0., opposing_nominal = 0.;
        for (const auto &initial : initial_regiments_) {
            const auto *regiment = battle::FindRegiment(world, initial.id);
            const auto strength = regiment ? Strength(world, *regiment, initial.nominal_count, initial.ranged)
                                          : Readiness{};
            if (initial.id == own_) {
                own_strength = strength;
                own_nominal = initial.nominal_count;
            }
            if (initial.id == partner_ && initial.id != own_ && initial.team == team_) {
                partner_strength = strength;
                partner_nominal = initial.nominal_count;
            }
            if (initial.id == assignment.supported && initial.id != own_ && initial.team == team_)
                supported_strength = strength;
            if (initial.id == enemy_) {
                enemy_strength = strength;
                initial_enemy = initial.capability;
            }
            if (initial.team == team_) {
                friendly_total += initial.nominal_count * strength.capability;
                friendly_nominal += initial.nominal_count;
            } else {
                opposing_total += initial.nominal_count * strength.capability;
                opposing_nominal += initial.nominal_count;
            }
        }

        Metrics result;
        result.preserve = own_strength.capability;
        const double enemy_capability = field_metrics_ ? enemy_strength.fighting_capability : enemy_strength.capability;
        result.combat = initial_enemy > 0. ? Clamp(1. - enemy_capability / initial_enemy) : 0.;
        result.rout = enemy && enemy_strength.living > 0. && enemy->panic ? 1. : 0.;
        const double brigade_nominal = own_nominal + partner_nominal;
        if (brigade_nominal > 0.)
            result.brigade = (own_nominal * result.preserve +
                partner_nominal * partner_strength.capability) / brigade_nominal;
        const double friendly = friendly_nominal > 0. ? friendly_total / friendly_nominal : 0.;
        const double opposing = opposing_nominal > 0. ? opposing_total / opposing_nominal : 0.;
        const double balance = Clamp(.5 + .5 * (friendly - opposing));
        const double outcome = world.outcome == battle::BattleOutcome::Victory ?
            double(world.winner_team == team_) : .5;
        result.army = .35 * balance + .65 * outcome;
        if (!own || own_strength.living == 0.)
            return result;

        if (supported && supported->team == team_ && assignment.supported != own_) {
            const double distance = Distance(own->pose.position, supported->pose.position);
            const double proximity = Clamp(1. - (distance - 8.) / 20.);
            result.support = proximity * std::sqrt(result.preserve * supported_strength.capability);
        }
        if (field_metrics_) {
            result.mission_score = FieldTaskSucceeded(world, *own, assignment);
            return result;
        }

        const double objective_distance = Distance(own->pose.position, objective_);
        const double position = Clamp(1. - (objective_distance - objective_radius_) / (2. * objective_radius_));
        const double advance = Clamp((initial_distance_ - objective_distance) /
                                     std::max(initial_distance_ - objective_radius_, 1.));
        const double enemy_distance = enemy ? Distance(own->pose.position, enemy->pose.position) : 0.;
        const double enemy_on_objective = enemy ?
            Clamp(1. - (Distance(enemy->pose.position, objective_) - objective_radius_) / objective_radius_) *
                enemy_strength.capability : 0.;
        const double organization = own->panic ? .2 : 1.;
        switch (mission_) {
        case Mission::Attack:
            result.mission_score = .45 * std::max(advance, position) +
                .35 * position * (1. - enemy_on_objective) + .2 * result.combat;
            break;
        case Mission::Defend:
            result.mission_score = position * (.7 + .3 * (1. - enemy_on_objective));
            break;
        case Mission::Support:
            result.mission_score = (.8 + .2 * position) * result.support;
            break;
        case Mission::Withdraw: {
            const double separation = enemy_strength.living > 0. && enemy && !enemy->panic ?
                Clamp((enemy_distance - initial_separation_) / std::max(objective_radius_, 5.)) : 1.;
            result.mission_score = (.55 * std::max(advance, position) + .45 * position * separation) *
                std::sqrt(result.preserve);
            break;
        }
        case Mission::Reserve:
            result.mission_score = .65 * result.preserve * position + .35 * result.preserve;
            break;
        }
        result.mission_score = Clamp(organization * result.mission_score);
        return result;
    }

    static bool NeedsMovement(Mission mission) { return mission != Mission::Defend && mission != Mission::Reserve; }

    static bool HoldingPost(const battle::RegimentState *own, const FieldAssignment &assignment) {
        return !NeedsMovement(assignment.mission) && own && !own->panic &&
               Distance(own->pose.position, assignment.objective) <= assignment.radius;
    }

    double Penalty(const battle::World &world, const Metrics &sample) const {
        const double observations = std::max(observed_seconds_, 1u);
        const double stall = stalled_seconds_ / observations;
        const double idle = idle_seconds_ / observations;
        const double order_churn = Clamp(rapid_changes_ / std::max(3., observations / 30.));
        const auto *own = battle::FindRegiment(world, own_);
        const auto assignment = Assignment(world);
        const bool abandoned = !NeedsMovement(assignment.mission) && own &&
            Distance(own->pose.position, assignment.objective) > 3. * assignment.radius;
        const bool deadline = Elapsed(world) >= horizon_ && !HoldingPost(own, assignment);
        const double unattended = 1. - sample.mission_score;
        return Clamp(.22 * stall + .16 * idle + .24 * order_churn +
                     .18 * (abandoned ? 1. : 0.) + .20 * (deadline ? unattended : 0.));
    }

    battle::Tick Elapsed(const battle::World &world) const { return world.tick - start_tick_; }

    battle::RegimentId own_, partner_, enemy_, supported_regiment_;
    battle::command::NodeId field_node_{};
    Mission mission_;
    battle::Vec3 objective_, last_position_{};
    int team_{};
    double objective_radius_{AssignedObjectiveRadiusM}, initial_distance_{}, initial_separation_{}, best_progress_{}, progress_at_order_change_{};
    battle::Tick horizon_, start_tick_, last_observed_tick_, last_progress_tick_{};
    std::optional<battle::Tick> last_order_change_;
    bool field_metrics_{}, require_support_presence_{};
    unsigned observed_seconds_{}, stalled_seconds_{}, idle_seconds_{}, rapid_changes_{};
    std::vector<InitialRegiment> initial_regiments_;
    std::optional<Metrics> at_15_, at_60_;
};

} // namespace campaign
