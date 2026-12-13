#include "RegimentCampaignField.h"
#include "RegimentCampaignMetrics.h"
#include "RegimentCampaignRecovery.h"
#include "RegimentCampaignRout.h"
#include "battle/Combat.h"
#include "battle/RegimentShadow.h"
#include "battle/Simulation.h"
#include "battle/Snapshot.h"
#include "battle/command/Services.h"
#include "json.hpp"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>
#include <stdexcept>

namespace {

using namespace battle;
namespace command = battle::command;
using campaign::Mission;

constexpr Tick TicksPerSecond = 20;
constexpr Tick DecisionInterval = 15 * TicksPerSecond;
constexpr std::array<Tick, 4> CheckpointSeconds{180, 300, 600, 900};
constexpr size_t Teams = 2;
constexpr size_t RegimentsPerTeam = 3;
constexpr size_t Pilot = 0, Partner = 1, Outside = 2;

struct CampaignLimits {
    Tick horizon = 600 * TicksPerSecond;
    unsigned max_switches = 30;
};

struct ExperimentalRules {
    bool bounded_field{}, recover_attack{}, rout_victory{};

    bool Enabled() const { return bounded_field || recover_attack || rout_victory; }
};

enum class Split : unsigned { Train, Validation, Test };
enum class Action : unsigned { Fsm, Hold, Attack, Flank, Withdraw };

constexpr std::array<std::string_view, 3> SplitNames{"train", "val", "test"};
constexpr std::array<std::string_view, 5> MissionNames{"attack", "defend", "support", "withdraw", "reserve"};
constexpr std::array<std::string_view, 5> ActionNames{"fsm", "hold", "attack", "flank", "withdraw"};

uint64_t MixSeed(uint64_t seed) {
    seed = (seed ^ (seed >> 30)) * 0xbf58476d1ce4e5b9ULL;
    seed = (seed ^ (seed >> 27)) * 0x94d049bb133111ebULL;
    return seed ^ (seed >> 31);
}

Split EpisodeSplit(uint64_t episode) {
    switch (episode % 10) {
    case 1:
    case 6:
        return Split::Validation;
    case 2:
    case 7:
        return Split::Test;
    default:
        return Split::Train;
    }
}

RegimentId Regiment(size_t team, size_t role) {
    return {1 + team * RegimentsPerTeam + role};
}

command::NodeId Leaf(size_t team, size_t role) {
    return {Regiment(team, role).value};
}

command::NodeId Parent(size_t team, size_t role) {
    return {7 + team * 2 + size_t(role == Outside)};
}

struct Battlefield {
    Scenario scenario;
    std::array<Vec3, Teams> objectives;
    Tick decision_tick{};
    Mission mission{};
    Action opening_action{};
};

Battlefield MakeBattlefield(uint64_t episode, uint64_t seed, Split split) {
    auto sample = [seed](float lo, float hi) mutable {
        seed += 0x9e3779b97f4a7c15ULL;
        const float fraction = float(MixSeed(seed) >> 40) / 16777216.f;
        return lo + (hi - lo) * fraction;
    };
    Battlefield field;
    field.mission = Mission((episode + episode / 10) % MissionNames.size());
    constexpr std::array<Tick, 6> opening_seconds{0, 3, 8, 15, 25, 45};
    field.decision_tick = std::max<Tick>(1, TicksPerSecond * opening_seconds[MixSeed(seed) % opening_seconds.size()]);
    field.opening_action = Action(MixSeed(seed + 13) % ActionNames.size());

    auto &scenario = field.scenario;
    scenario.rules.local_melee = true;
    scenario.rules.adaptive_battle = true;
    scenario.rules.regiment_tactics = true;
    scenario.rules.linear_infantry = true;
    scenario.rules.mixed_rank_tactics = true;
    scenario.rules.sustained_melee = true;
    auto &hierarchy = scenario.command_setup.emplace().hierarchy;

    // Hold out different deployment geometries while alternating the side of the brigade partner.
    const float wing = sample(0.f, 1.f) < .5f ? -1.f : 1.f;
    const float depth = sample(11.f, 24.f);
    const float shift = split == Split::Train ? sample(-4.f, 4.f) :
        split == Split::Validation ? sample(5.f, 9.f) : sample(10.f, 15.f);
    const float bearing = sample(-Pi, Pi);
    const auto axis = Forward(bearing);
    const auto lateral = Right(bearing) * wing;
    const float frontage = sample(7.f, 11.f);
    const std::array<float, RegimentsPerTeam> offsets{0, frontage, -frontage * 1.25f};
    const std::array<float, RegimentsPerTeam> echelons{0, sample(-3.f, 3.f), sample(-3.f, 7.f)};
    for (size_t team = 0; team < Teams; ++team) {
        const float sign = team == 0 ? 1.f : -1.f;
        const auto forward = axis * sign;
        for (const size_t role : {Pilot, Outside}) {
            command::CommandNode parent;
            parent.id = Parent(team, role);
            parent.level = command::Level::Group;
            parent.team = int32_t(team);
            parent.children.push_back(Leaf(team, role));
            if (role == Pilot)
                parent.children.push_back(Leaf(team, Partner));
            hierarchy.nodes.push_back(parent);
        }

        for (size_t role = 0; role < RegimentsPerTeam; ++role) {
            const auto id = Regiment(team, role);
            const auto count = unsigned(sample(5.f, 10.f));
            const auto muskets = unsigned(sample(2.f, float(count)));
            const auto ammunition = unsigned(sample(2.f, 9.f));
            RegimentSpec regiment;
            regiment.id = id;
            regiment.team = int32_t(team);
            const auto position = lateral * (sign * (shift + offsets[role])) - forward * (depth + echelons[role]);
            regiment.pose = {position, bearing + (team ? Pi : 0.f) + sample(-.35f, .35f)};
            regiment.formation = {(count + 1) / 2, 1.1f, .25f};
            regiment.speed = sample(2.7f, 3.6f);
            regiment.initial_morale = sample(.65f, 1.f);
            regiment.initial_fatigue = sample(0.f, .2f);
            regiment.rally_point = position - forward * 16.f;
            scenario.regiments.push_back(regiment);

            for (unsigned i = 0; i < count; ++i) {
                UnitSpec unit;
                unit.id = {id.value * 100 + i + 1};
                unit.regiment = id;
                unit.pose = regiment.pose;
                unit.health = 21.f;
                unit.speed = 3.8f;
                unit.weapon = {3.9f, 1.97f, 21, 4, 20.f, .8f};
                if (i > 0 && i <= muskets) {
                    unit.ranged_weapon = RangedWeapon::Musket;
                    unit.archer = true;
                    unit.weapon = {12.3f, 81.f, 302, 10, 408.f, .56f};
                    unit.ammunition = ammunition;
                    unit.kneeling_fire = true;
                }
                scenario.units.push_back(unit);
            }
            OfficerSpec officer;
            officer.id = {id.value};
            officer.unit = {id.value * 100 + 1};
            officer.lead_dist = 30.f;
            officer.lead_skill = .7f;
            scenario.officers.push_back(officer);

            command::CommandNode node;
            node.id = Leaf(team, role);
            node.parent = Parent(team, role);
            node.level = command::Level::Regiment;
            node.team = int32_t(team);
            node.commander = officer.id;
            node.regiment = id;
            hierarchy.nodes.push_back(node);

            command::OfficerProfile profile;
            profile.officer = officer.id;
            profile.initiative = 1.f;
            profile.aggression = sample(.4f, .95f);
            profile.caution = sample(0.f, .4f);
            profile.discipline = .8f;
            profile.command_radius_m = 80.f;
            profile.reevaluation_ticks = 40;
            profile.minimum_commitment_ticks = 20;
            hierarchy.officers.push_back(profile);
        }

        const auto &pilot = scenario.regiments[team * RegimentsPerTeam + Pilot];
        const auto &partner = scenario.regiments[team * RegimentsPerTeam + Partner];
        switch (field.mission) {
        case Mission::Attack:
            field.objectives[team] = {};
            break;
        case Mission::Defend:
            field.objectives[team] = pilot.pose.position + forward * 3.f;
            break;
        case Mission::Support:
            field.objectives[team] = partner.pose.position + forward * (depth * .55f);
            break;
        case Mission::Withdraw:
            field.objectives[team] = pilot.rally_point;
            break;
        case Mission::Reserve:
            field.objectives[team] = pilot.pose.position - forward * 6.f;
            break;
        }
    }
    if (field.mission == Mission::Attack)
        scenario.objective = ScenarioObjective{{}, 5.f, -1};
    return field;
}

auto &CampaignCommandState(auto &world) {
    if (!world.command_state)
        throw std::runtime_error("BattleCore omitted the campaign command state.");
    return *world.command_state;
}

auto &Runtime(auto &state, command::NodeId node) {
    auto runtime = std::ranges::find(state.nodes, node, &command::NodeRuntime::node);
    if (runtime == state.nodes.end())
        throw std::runtime_error("BattleCore omitted a campaign regiment runtime.");
    return *runtime;
}

command::LocalSituation Observe(const World &world, size_t team) {
    const auto &hierarchy = CampaignCommandState(world).hierarchy;
    auto result = command::BuildSituation(world, hierarchy, Leaf(team, Pilot), world.tick);
    if (!result.value)
        throw std::runtime_error("BattleCore rejected regiment observation.");
    return std::move(*result.value);
}

const command::KnownContact *NearestEnemy(const command::LocalSituation &situation) {
    const auto &contacts = situation.contacts;
    auto enemy = std::ranges::find(contacts, command::Allegiance::Enemy, &command::KnownContact::allegiance);
    return enemy == contacts.end() ? nullptr : &*enemy;
}

RegimentId RequiredEnemy(const command::LocalSituation &situation) {
    const auto *enemy = NearestEnemy(situation);
    if (!enemy)
        throw std::runtime_error("A campaign decision needs an observable enemy.");
    return enemy->regiment;
}

command::CommandTask Assignment(size_t team, size_t role, command::TaskKind action, Vec3 point,
                                RegimentId target = {}) {
    command::CommandTask task;
    task.issuer = Parent(team, role);
    task.recipient = Leaf(team, role);
    task.action = action;
    task.intent.objective_position = point;
    task.intent.objective_radius_m = campaign::AssignedObjectiveRadiusM;
    task.intent.target_regiment = target;
    task.authority.may_pursue = bool(target);
    task.authority.may_change_target = bool(target);
    return task;
}

command::TaskId Submit(World &world, const command::CommandTask &task) {
    const auto submitted = command::SubmitTask(world, task);
    if (!submitted.value)
        throw std::runtime_error("BattleCore rejected a campaign order: " + std::string(submitted.reason));
    return *submitted.value;
}

command::CommandTask MissionTask(const Battlefield &field, size_t team, RegimentId enemy) {
    using command::TaskKind;
    const auto objective = field.objectives[team];
    switch (field.mission) {
    case Mission::Attack:
        return Assignment(team, Pilot, enemy ? TaskKind::Attack : TaskKind::MoveToArea, objective, enemy);
    case Mission::Defend:
        return Assignment(team, Pilot, TaskKind::Defend, objective);
    case Mission::Support:
        return Assignment(team, Pilot, TaskKind::Support, objective, Regiment(team, Partner));
    case Mission::Withdraw:
        return Assignment(team, Pilot, TaskKind::Withdraw, objective);
    case Mission::Reserve:
        return Assignment(team, Pilot, TaskKind::Reserve, objective);
    }
    throw std::logic_error("Unknown campaign mission.");
}

struct DuelActivity {
    struct Interval {
        uint64_t attacks_launched{}, hits{}, deaths{};
    } interval;
    std::optional<Tick> last_attack, last_death;

    void Record(std::span<const BattleEvent> events) {
        for (const auto &event : events) {
            switch (event.kind) {
            case EventKind::AttackLaunched:
                ++interval.attacks_launched;
                last_attack = event.tick;
                break;
            case EventKind::Hit:
                ++interval.hits;
                break;
            case EventKind::Died:
                ++interval.deaths;
                last_death = event.tick;
                break;
            default:
                break;
            }
        }
    }
};

void Advance(World &world, command::CommandState &state, const NavigationService &navigation,
             DuelActivity *activity = nullptr) {
    // Group staff are external to this experiment. Keep the regiment FSMs and their outgoing
    // reports, but prevent those reports from waking a vacant parent to replace an assignment.
    for (auto &runtime : state.nodes)
        if (runtime.node.value > Teams * RegimentsPerTeam)
            runtime.schedule.next_think_tick = std::numeric_limits<Tick>::max();
    for (auto &message : state.communications.messages)
        if (message.recipient.value > Teams * RegimentsPerTeam && message.delivery_tick <= world.tick)
            message.delivery_tick = std::numeric_limits<Tick>::max();
    const auto result = Step(world, {}, {}, navigation);
    if (!result)
        throw std::runtime_error("BattleCore rejected a campaign step.");
    if (activity)
        activity->Record(result.value.events);
}

class CampaignBranch {
  public:
    CampaignBranch(World &world, const ExperimentalRules &rules) : rules_(rules), start_tick_(world.tick) {
        if (rules_.bounded_field)
            world.scenario.field_bounds = campaign::CampaignFieldBounds(world);
        if (rules_.rout_victory)
            rout_.Update(world, TicksPerSecond);
    }

    void StepBattle(World &world, command::CommandState &state, const NavigationService &navigation,
                    DuelActivity *activity = nullptr) {
        if (rules_.recover_attack && (world.tick - start_tick_) % TicksPerSecond == 0)
            recoveries += campaign::RecoverAttack(world, recovery_);
        Advance(world, state, navigation, activity);
        if (rules_.rout_victory)
            rout_resolution = rout_.Update(world, TicksPerSecond);
    }

    uint64_t recoveries{};
    campaign::RoutResolution rout_resolution{};

  private:
    const ExperimentalRules &rules_;
    Tick start_tick_;
    campaign::AttackRecovery recovery_;
    campaign::RoutVictory rout_;
};

struct Candidate {
    Action action{};
    std::optional<command::CommandTask> task;
};

struct Selection {
    Action action{Action::Fsm};
    command::CommandTask assignment;
    Tick changed_at{};
};

std::array<Candidate, 5> Candidates(const command::LocalSituation &situation, size_t team,
                                    const Selection &previous) {
    using command::TaskKind;
    std::array<Candidate, 5> candidates{{
        {Action::Fsm, {}},
        {Action::Hold, Assignment(team, Pilot, TaskKind::HoldArea, situation.own.pose.position)},
        {Action::Attack, {}},
        {Action::Flank, {}},
        {Action::Withdraw, Assignment(team, Pilot, TaskKind::Withdraw, situation.rally_point)},
    }};
    if (const auto *enemy = NearestEnemy(situation)) {
        const auto target = enemy->estimated_pose;
        const auto flank = target.position - Right(target.yaw) * 12.f - Forward(target.yaw) * 3.f;
        auto flank_task = Assignment(team, Pilot, TaskKind::Flank, flank, enemy->regiment);
        const auto approach = target.position - flank;
        flank_task.intent.flank_waypoint = Pose{flank, std::atan2(approach.y, approach.x)};
        candidates[unsigned(Action::Attack)].task = Assignment(team, Pilot, TaskKind::Attack, target.position,
                                                               enemy->regiment);
        candidates[unsigned(Action::Flank)].task = flank_task;
    }
    if (previous.action != Action::Fsm && candidates[unsigned(previous.action)].task)
        candidates[unsigned(previous.action)].task = previous.assignment;
    return candidates;
}

bool ChangeSelection(World &world, size_t team, const Battlefield &field,
                     const command::LocalSituation &situation, const Candidate &choice, Selection &previous) {
    if (choice.action == previous.action)
        return false;
    const auto *enemy = NearestEnemy(situation);
    const auto task = choice.task.value_or(MissionTask(field, team, enemy ? enemy->regiment : RegimentId{}));
    previous.action = choice.action;
    // The attack brain follows the target rather than the initial position recorded in the request.
    const auto &old = previous.assignment;
    if (task.action == old.action && task.intent.target_regiment == old.intent.target_regiment &&
        (task.action == command::TaskKind::Attack || task.intent == old.intent))
        return false;
    const auto id = Submit(world, task);
    for (auto &order : Runtime(CampaignCommandState(world), Leaf(team, Pilot)).orders)
        if (order.id != id && order.status == command::TaskStatus::Active)
            order.status = command::TaskStatus::Cancelled;
    previous.assignment = task;
    previous.changed_at = world.tick;
    return true;
}

struct DecisionStart {
    World world;
    std::array<Selection, Teams> previous;
};

DecisionStart StartAtDecision(const Battlefield &field, uint64_t seed, const NavigationService &navigation) {
    auto result = CreateWorld(field.scenario, seed);
    if (!result) {
        std::string message = "BattleCore rejected a campaign scenario.";
        if (!result.diagnostics.empty())
            message += ' ' + result.diagnostics.front().message;
        throw std::runtime_error(message);
    }
    DecisionStart start{std::move(result.value), {}};
    auto &world = start.world;
    auto &state = CampaignCommandState(world);
    auto feasible = [](const World &candidate) {
        return candidate.outcome == BattleOutcome::Running && NearestEnemy(Observe(candidate, 0)) &&
               NearestEnemy(Observe(candidate, 1));
    };
    if (!feasible(world))
        throw std::runtime_error("Both regiments need an observable enemy at deployment.");
    for (size_t team = 0; team < Teams; ++team) {
        const auto situation = Observe(world, team);
        auto &selection = start.previous[team];
        selection.assignment = MissionTask(field, team, RequiredEnemy(situation));
        Submit(world, selection.assignment);
        for (const size_t role : {Partner, Outside}) {
            const auto enemy = Regiment(1 - team, role);
            const auto *target = FindRegiment(world, enemy);
            if (!target)
                throw std::runtime_error("BattleCore omitted a campaign regiment.");
            Submit(world, Assignment(team, role, command::TaskKind::Attack,
                                     target->pose.position, enemy));
        }
    }
    Advance(world, state, navigation);
    // If contact is lost in the opening, keep the latest feasible checkpoint for both sides.
    DecisionStart checkpoint = start;
    constexpr Tick ScriptedOrderTick = 7 * TicksPerSecond;
    while (world.tick < field.decision_tick && world.outcome == BattleOutcome::Running) {
        if (world.tick == ScriptedOrderTick && field.opening_action != Action::Fsm) {
            for (size_t team = 0; team < Teams; ++team) {
                const auto situation = Observe(world, team);
                auto &selection = start.previous[team];
                const auto choice = Candidates(situation, team, selection)[unsigned(field.opening_action)];
                if (choice.task && situation.own.living && !situation.own.panic)
                    ChangeSelection(world, team, field, situation, choice, selection);
            }
        }
        Advance(world, state, navigation);
        if (world.tick % TicksPerSecond == 0 && feasible(world))
            checkpoint = start;
    }
    return checkpoint;
}

constexpr auto FeatureNames = std::to_array<std::string_view>({
    "f_state_elapsed_s", "f_state_own_living", "f_state_own_initial", "f_state_morale", "f_state_fatigue",
    "f_state_cohesion", "f_state_panic", "f_state_ammunition_fraction", "f_state_under_ranged_fire",
    "f_state_enemy_count_known", "f_state_enemy_living_known", "f_state_enemy_nearest_living",
    "f_state_enemy_forward_m", "f_state_enemy_right_m", "f_state_enemy_facing_forward", "f_state_enemy_facing_right",
    "f_state_brigade_living_known", "f_state_army_living_known", "f_state_partner_visible",
    "f_state_partner_forward_m", "f_state_partner_right_m", "f_state_officer_aggression", "f_state_officer_caution",
    "f_state_objective_forward_m", "f_state_objective_right_m", "f_state_rally_forward_m", "f_state_rally_right_m",
    "f_state_mission_attack", "f_state_mission_defend", "f_state_mission_support", "f_state_mission_withdraw",
    "f_state_mission_reserve", "f_state_previous_fsm", "f_state_previous_hold", "f_state_previous_attack",
    "f_state_previous_flank", "f_state_previous_withdraw", "f_state_order_present", "f_state_order_age_s",
    "f_state_order_forward_m", "f_state_order_right_m", "f_state_fsm_goal_forward_m", "f_state_fsm_goal_right_m",
    "f_state_fsm_attacking", "f_state_fsm_withdrawing", "f_action_fsm", "f_action_hold", "f_action_attack",
    "f_action_flank", "f_action_withdraw", "f_action_destination_forward_m", "f_action_destination_right_m",
    "f_action_matches_previous",
});

using FeatureVector = std::array<double, FeatureNames.size()>;

static_assert(FeatureNames == battle::regiment_shadow::FeatureNames);

FeatureVector Features(const World &world, size_t team, const Battlefield &field,
                       const command::LocalSituation &situation, Action previous, const Candidate &candidate) {
    const auto &own = situation.own;
    const auto position = own.pose.position;
    const auto forward = Forward(own.pose.yaw);
    const auto right = Right(own.pose.yaw);
    const auto &state = CampaignCommandState(world);
    const auto &runtime = Runtime(state, Leaf(team, Pilot));
    const auto &memory = runtime.memory;
    const auto &orders = runtime.orders;
    // At tick zero the valid delivered mission can still be waiting for its first FSM evaluation.
    const auto task = memory.active_task ? std::ranges::find(orders, memory.active_task, &command::CommandTask::id) :
        std::ranges::find(orders, command::TaskStatus::Active, &command::CommandTask::status);
    const bool ordered = task != orders.end() && task->status == command::TaskStatus::Active;
    const auto order_offset = ordered ? task->intent.objective_position - position : Vec3{};
    const auto goal_offset = memory.recent_decisions.empty() ? Vec3{} : memory.goal - position;
    const auto *profile = command::FindProfile(state.hierarchy, OfficerId{Regiment(team, Pilot).value});
    if (!profile)
        throw std::runtime_error("BattleCore omitted a campaign officer profile.");
    const auto *enemy = NearestEnemy(situation);
    const auto enemy_offset = enemy ? enemy->estimated_pose.position - position : Vec3{};
    const auto enemy_facing = enemy ? Forward(enemy->estimated_pose.yaw) : Vec3{};
    const auto partner = std::ranges::find(situation.contacts, Regiment(team, Partner), &command::KnownContact::regiment);
    const bool partner_visible = partner != situation.contacts.end();
    const auto partner_offset = partner_visible ? partner->estimated_pose.position - position : Vec3{};
    const auto objective_offset = field.objectives[team] - position;
    const auto rally_offset = situation.rally_point - position;
    const auto destination = candidate.task ? candidate.task->intent.objective_position - position : Vec3{};
    double enemy_count = 0, enemy_living = 0, army_living = own.living;
    for (const auto &contact : situation.contacts) {
        if (contact.allegiance == command::Allegiance::Enemy) {
            ++enemy_count;
            enemy_living += contact.estimated_strength.value_or(0);
        } else if (contact.allegiance == command::Allegiance::Friendly) {
            army_living += contact.estimated_strength.value_or(0);
        }
    }
    const double brigade_living = own.living + (partner_visible ? partner->estimated_strength.value_or(0) : 0);
    return {
        double(world.tick) / TicksPerSecond, double(own.living), double(own.initial), own.morale.value_or(0),
        own.fatigue.value_or(0), own.cohesion.value_or(0), double(own.panic), own.ammunition_fraction.value_or(0),
        double(own.under_ranged_fire), enemy_count, enemy_living, enemy ? enemy->estimated_strength.value_or(0) : 0,
        Dot(enemy_offset, forward), Dot(enemy_offset, right), Dot(enemy_facing, forward), Dot(enemy_facing, right),
        brigade_living, army_living, double(partner_visible), Dot(partner_offset, forward), Dot(partner_offset, right),
        profile->aggression, profile->caution, Dot(objective_offset, forward), Dot(objective_offset, right),
        Dot(rally_offset, forward), Dot(rally_offset, right), double(field.mission == Mission::Attack),
        double(field.mission == Mission::Defend), double(field.mission == Mission::Support),
        double(field.mission == Mission::Withdraw), double(field.mission == Mission::Reserve),
        double(previous == Action::Fsm), double(previous == Action::Hold), double(previous == Action::Attack),
        double(previous == Action::Flank), double(previous == Action::Withdraw), double(ordered),
        ordered ? double(world.tick - task->created_tick) / TicksPerSecond : 0,
        Dot(order_offset, forward), Dot(order_offset, right), Dot(goal_offset, forward), Dot(goal_offset, right),
        double(memory.state == command::FsmState::Attacking), double(memory.state == command::FsmState::Withdrawing),
        double(candidate.action == Action::Fsm), double(candidate.action == Action::Hold),
        double(candidate.action == Action::Attack), double(candidate.action == Action::Flank),
        double(candidate.action == Action::Withdraw), Dot(destination, forward), Dot(destination, right),
        double(candidate.action == previous),
    };
}

class Policy {
public:
    explicit Policy(const std::string &name) {
        if (name == "fsm")
            return;
        std::ifstream input(std::filesystem::path{name}, std::ios::binary);
        if (!input)
            throw std::invalid_argument("Cannot open campaign policy: " + name);
        const std::string contents{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
        const auto model = nlohmann::json::parse(contents);
        uint64_t hash = 14695981039346656037ULL;
        for (const unsigned char byte : contents)
            hash = (hash ^ byte) * 1099511628211ULL;
        identity_ = "policy/" + std::to_string(hash);
        if (model.at("schema_version") != 1 || model.at("feature_names") != nlohmann::json(FeatureNames))
            throw std::invalid_argument("Campaign policy feature names or schema do not match trials.csv: " + name);
        const auto &norm = model.at("normalization");
        means_ = ReadFeatures(norm.at("mean"));
        scales_ = ReadFeatures(norm.at("scale"));
        if (std::ranges::any_of(scales_, [](double scale) { return scale <= 0; }))
            throw std::invalid_argument("Campaign policy normalization scales must be positive.");
        const auto &layers = model.at("layers");
        if (!layers.is_array() || layers.size() != 2 || layers.at(0).at("activation") != "relu" ||
            layers.at(1).at("activation") != "linear")
            throw std::invalid_argument("Campaign policy needs two layers with ReLU and linear activation.");
        const auto &first = layers.at(0);
        const auto &weights = first.at("weight");
        if (!weights.is_array() || weights.empty())
            throw std::invalid_argument("Campaign policy needs a nonempty hidden layer.");
        hidden_bias_ = ReadVector(first.at("bias"), weights.size());
        for (const auto &row : weights)
            hidden_weights_.push_back(ReadFeatures(row));
        const auto &second = layers.at(1);
        const auto &output = second.at("weight");
        if (!output.is_array() || output.size() != 1)
            throw std::invalid_argument("Campaign policy needs one output neuron.");
        output_weights_ = ReadVector(output.at(0), weights.size());
        output_bias_ = ReadVector(second.at("bias"), 1).front();
    }

    Candidate Choose(const World &world, size_t team, const Battlefield &field,
                     const command::LocalSituation &situation, const Selection &previous) const {
        const auto candidates = Candidates(situation, team, previous);
        auto best = candidates.front();
        if (hidden_weights_.empty())
            return best;
        auto best_score = Score(Features(world, team, field, situation, previous.action, best));
        for (const auto &choice : candidates) {
            if (!choice.task)
                continue;
            const auto score = Score(Features(world, team, field, situation, previous.action, choice));
            if (score > best_score) {
                best_score = score;
                best = choice;
            }
        }
        return best;
    }

    bool IsFsm() const { return hidden_weights_.empty(); }
    std::string_view Identity() const { return identity_; }

    double Score(FeatureVector features) const {
        for (size_t feature = 0; feature < features.size(); ++feature)
            features[feature] = (features[feature] - means_[feature]) / scales_[feature];
        double score = output_bias_;
        for (size_t unit = 0; unit < hidden_weights_.size(); ++unit) {
            double activation = hidden_bias_[unit];
            for (size_t feature = 0; feature < features.size(); ++feature)
                activation += features[feature] * hidden_weights_[unit][feature];
            score += std::max(0., activation) * output_weights_[unit];
        }
        if (!std::isfinite(score))
            throw std::runtime_error("Campaign policy produced a non-finite score.");
        return score;
    }

private:
    static std::vector<double> ReadVector(const nlohmann::json &value, size_t size) {
        if (!value.is_array() || value.size() != size)
            throw std::invalid_argument("Campaign policy numeric array has the wrong length.");
        std::vector<double> result;
        result.reserve(size);
        for (const auto &entry : value) {
            if (!entry.is_number() || !std::isfinite(entry.get<double>()))
                throw std::invalid_argument("Campaign policy needs finite numeric weights.");
            result.push_back(entry.get<double>());
        }
        return result;
    }

    static FeatureVector ReadFeatures(const nlohmann::json &value) {
        const auto numbers = ReadVector(value, FeatureNames.size());
        FeatureVector result;
        std::ranges::copy(numbers, result.begin());
        return result;
    }

    FeatureVector means_{}, scales_{};
    std::string identity_ = "fsm";
    std::vector<FeatureVector> hidden_weights_;
    std::vector<double> hidden_bias_, output_weights_;
    double output_bias_{};
};

using Headcounts = std::array<unsigned, Teams>;

Headcounts Living(const World &world) {
    Headcounts counts{};
    for (const auto &unit : world.units)
        if (unit.alive)
            ++counts[UnitTeam(world, unit)];
    return counts;
}

double LossTrade(const Headcounts &initial, const Headcounts &survivors, size_t team) {
    const auto fraction = [&](size_t side) {
        return initial[side] ? double(survivors[side]) / initial[side] : 0.;
    };
    return fraction(team) - fraction(1 - team);
}

campaign::Tracker Track(const DecisionStart &start, const Battlefield &field, size_t team, RegimentId enemy,
                        Tick horizon) {
    return {start.world, Regiment(team, Pilot), Regiment(team, Partner), enemy, field.mission,
            field.objectives[team], horizon, start.previous[team].changed_at};
}

void WriteTrialsHeader(std::ostream &out) {
    out << "split,episode,action,baseline,utility,own_alive,enemy_alive,win,mission,mission_score"
           ",combat,preserve,rout,support,speed,penalty,brigade,army";
    for (const auto feature : FeatureNames)
        out << ',' << feature;
    out << '\n';
}

bool HasCommander(const World &world, size_t team) {
    const auto *node = command::FindNode(CampaignCommandState(world).hierarchy, Leaf(team, Pilot));
    return node && bool(node->commander);
}

bool Eligible(const command::LocalSituation &situation, bool commander) {
    return commander && situation.own.living && !situation.own.panic;
}

void Reconsider(World &world, size_t team, const Battlefield &field, const Policy &policy,
                Selection &previous, unsigned &switches, unsigned max_switches, campaign::Tracker &tracker) {
    if (switches >= max_switches)
        return;
    const auto situation = Observe(world, team);
    if (!Eligible(situation, HasCommander(world, team)))
        return;
    const auto choice = policy.Choose(world, team, field, situation, previous);
    if (ChangeSelection(world, team, field, situation, choice, previous)) {
        ++switches;
        tracker.Observe(world, true);
    }
}

void RunTrials(std::ostream &out, const DecisionStart &start, const Battlefield &field, uint64_t episode,
               Split split, const NavigationService &navigation, const Policy *continuation,
               const CampaignLimits &limits, const ExperimentalRules &rules) {
    const auto situation = Observe(start.world, 0);
    const auto enemy = RequiredEnemy(situation);
    const auto initial = Living(start.world);
    for (const auto &candidate : Candidates(situation, 0, start.previous[0])) {
        auto previous = start.previous[0];
        const auto features = Features(start.world, 0, field, situation, previous.action, candidate);
        World world = start.world;
        CampaignBranch branch(world, rules);
        // Step updates the initialized command state and runtime nodes in place.
        auto &state = CampaignCommandState(world);
        const auto &pilot = Runtime(state, Leaf(0, Pilot));
        auto tracker = Track(start, field, 0, enemy, limits.horizon);
        if (ChangeSelection(world, 0, field, situation, candidate, previous))
            tracker.Observe(world, true);
        unsigned switches{};
        do {
            const auto before_step = world.tick - start.world.tick;
            if (continuation && before_step && before_step % DecisionInterval == 0)
                Reconsider(world, 0, field, *continuation, previous, switches, limits.max_switches, tracker);
            const auto enrolled = state.next_task_id;
            branch.StepBattle(world, state, navigation);
            if (std::ranges::any_of(pilot.orders,
                                   [enrolled](const auto &order) { return order.id >= enrolled; }))
                throw std::runtime_error("An outside assignment reached a campaign pilot.");
            const auto elapsed = world.tick - start.world.tick;
            if (elapsed % TicksPerSecond == 0 || world.outcome != BattleOutcome::Running)
                tracker.Observe(world);
        } while (world.tick - start.world.tick < limits.horizon && world.outcome == BattleOutcome::Running);

        const auto survivors = Living(world);
        const auto metrics = tracker.Finish(world);
        const bool win = world.outcome == BattleOutcome::Victory && world.winner_team == 0;
        out << SplitNames[unsigned(split)] << ',' << episode << ',' << ActionNames[unsigned(candidate.action)]
            << ',' << (candidate.action == Action::Fsm) << ',' << LossTrade(initial, survivors, 0)
            << ',' << survivors[0] << ',' << survivors[1] << ',' << win
            << ',' << MissionNames[unsigned(field.mission)] << ',' << metrics.mission_score << ',' << metrics.combat
            << ',' << metrics.preserve << ',' << metrics.rout << ',' << metrics.support << ',' << metrics.speed
            << ',' << metrics.penalty << ',' << metrics.brigade << ',' << metrics.army;
        for (const double value : features)
            out << ',' << value;
        out << '\n';
    }
}

#include "RegimentCampaignFieldTrials.h"
#include "RegimentCampaignFieldDuels.h"

void WriteDuelsHeader(std::ostream &out) {
    out << "episode,mission,winner,left_mission,right_mission,left_utility,right_utility"
           ",left_alive,right_alive,left_switches,right_switches,outcome\n";
}

struct DuelResult {
    int winner;
    std::string_view outcome;
    Headcounts survivors;
};

DuelResult SummarizeDuel(const World &world) {
    const bool victory = world.outcome == BattleOutcome::Victory;
    return {victory ? world.winner_team : -1,
            victory ? "victory" : world.outcome == BattleOutcome::Draw ? "draw" : "timeout", Living(world)};
}

std::string_view ResolutionReason(const DuelResult &result, campaign::RoutResolution rout_resolution) {
    if (rout_resolution == campaign::RoutResolution::Rout)
        return "rout";
    if (rout_resolution == campaign::RoutResolution::DoubleRout)
        return "double_rout";
    return result.outcome == "victory" ? "elimination" : result.outcome;
}

void WriteCheckpoint(std::ostream &out, uint64_t episode, std::string_view mission, Tick seconds,
                     const DuelResult &result, const std::array<unsigned, Teams> &switches) {
    out << episode << ',' << mission << ',' << seconds << ',' << result.winner << ',' << result.outcome
        << ',' << result.survivors[0] << ',' << result.survivors[1] << ',' << switches[0] << ',' << switches[1] << '\n';
}

struct DuelActivityOutput {
    std::ostream &activity;
    std::ostream &regiments;
};

void WriteRegimentActivity(std::ostream &out, uint64_t episode, std::string_view mission, Tick seconds,
                           const World &world, const command::CommandState &state, const RegimentState &regiment,
                           const command::LocalSituation &sight, unsigned direct_enemy_count) {
    constexpr std::array<std::string_view, Teams> SideNames{"left", "right"};
    constexpr std::array<std::string_view, RegimentsPerTeam> RoleNames{"pilot", "partner", "outside"};
    constexpr std::array FsmNames{"idle", "deploying", "holding", "advancing", "attacking", "supporting",
                                  "regrouping", "withdrawing", "rallying", "reserve", "failed", "complete"};
    constexpr std::array TaskNames{"hold_area", "move_to_area", "attack", "defend", "screen", "support",
                                   "flank", "exploit", "reserve", "withdraw", "rally", "reform"};
    constexpr std::array OrderNames{"hold", "move_to", "attack", "withdraw", "rally", "hold_line", "fall_back",
                                    "brace", "pursue", "melee_assault", "attach_to_infantry"};
    constexpr std::array OrderStatusNames{"pending", "active", "completed", "failed", "cancelled"};
    static_assert(FsmNames.size() == unsigned(command::FsmState::Complete) + 1);
    static_assert(TaskNames.size() == unsigned(command::TaskKind::Reform) + 1);
    static_assert(OrderNames.size() == unsigned(OrderType::AttachToInfantry) + 1);
    static_assert(OrderStatusNames.size() == unsigned(OrderStatus::Cancelled) + 1);

    const auto &runtime = Runtime(state, sight.observer);
    const auto &orders = runtime.orders;
    const auto assignment = std::ranges::find(orders, runtime.memory.active_task, &command::CommandTask::id);
    const bool assigned = assignment != orders.end() && assignment->status == command::TaskStatus::Active;

    unsigned ranged = 0, with_ammo = 0;
    for (const auto id : regiment.units) {
        const auto *unit = FindUnit(world, id);
        if (unit && unit->alive && (unit->archer || unit->ranged_attack)) {
            ++ranged;
            with_ammo += HasProjectileAmmunition(world, *unit);
        }
    }
    const auto role = (regiment.id.value - 1) % RegimentsPerTeam;
    const auto &order = regiment.order;
    out << episode << ',' << mission << ',' << seconds << ',' << SideNames[regiment.team] << ',' << RoleNames[role]
        << ',' << regiment.id.value << ',' << sight.own.living << ',' << regiment.panic
        << ',' << bool(Commander(world, regiment.id)) << ',' << direct_enemy_count
        << ',' << FsmNames[unsigned(runtime.memory.state)]
        << ',' << (assigned ? TaskNames[unsigned(assignment->action)] : "none")
        << ',' << (order ? OrderNames[unsigned(order->type)] : "none")
        << ',' << (order ? OrderStatusNames[unsigned(order->status)] : "none")
        << ',' << OrderNames[unsigned(regiment.ai_action)] << ',' << regiment.melee_engaged
        << ',' << ranged << ',' << with_ammo << '\n';
}

void WriteActivity(const DuelActivityOutput &output, uint64_t episode, std::string_view mission, Tick seconds,
                   Tick started_at, const World &world, const Headcounts &survivors, DuelActivity &activity) {
    Headcounts panicking{}, with_direct_enemy{};
    std::optional<float> nearest_opposition;
    const auto &state = CampaignCommandState(world);
    for (const auto &regiment : world.regiments) {
        if (regiment.units.empty())
            continue;
        const auto sight = command::BuildSituation(world, state.hierarchy, command::NodeId{regiment.id.value}, world.tick);
        if (!sight.value)
            throw std::runtime_error("BattleCore rejected a campaign activity observation.");
        if (regiment.panic)
            panicking[regiment.team] += sight.value->own.living;
        const auto direct_enemy_count = std::ranges::count_if(sight.value->contacts, [](const auto &contact) {
            return contact.allegiance == command::Allegiance::Enemy &&
                   contact.source == command::ObservationSource::Direct;
        });
        if (direct_enemy_count)
            ++with_direct_enemy[regiment.team];
        // The aggregate keeps terminal snapshots, including at checkpoints after the duel has ended.
        if (world.outcome == BattleOutcome::Running && sight.value->own.living)
            WriteRegimentActivity(output.regiments, episode, mission, seconds, world, state, regiment,
                                  *sight.value, static_cast<unsigned>(direct_enemy_count));
        if (regiment.team == 0)
            for (const auto &enemy : world.regiments)
                if (enemy.team == 1 && !enemy.units.empty()) {
                    const auto gap = Distance(regiment.pose.position, enemy.pose.position);
                    nearest_opposition = std::min(nearest_opposition.value_or(gap), gap);
                }
    }
    const auto &counts = activity.interval;
    auto &out = output.activity;
    out << episode << ',' << mission << ',' << seconds
        << ',' << counts.attacks_launched << ',' << counts.hits << ',' << counts.deaths << ',';
    if (activity.last_attack)
        out << double(*activity.last_attack - started_at) / TicksPerSecond;
    out << ',';
    if (activity.last_death)
        out << double(*activity.last_death - started_at) / TicksPerSecond;
    out << ',' << survivors[0] << ',' << survivors[1] << ',' << panicking[0] << ',' << panicking[1]
        << ',' << with_direct_enemy[0] << ',' << with_direct_enemy[1] << ',';
    if (nearest_opposition)
        out << *nearest_opposition;
    out << '\n';
    activity.interval = {};
}

void RunDuel(std::ostream &out, std::ostream *checkpoints, const DuelActivityOutput *activity_out,
             std::ostream *resolution,
             const DecisionStart &start, const Battlefield &field,
             uint64_t episode, const NavigationService &navigation, const std::array<Policy, Teams> &policies,
             const CampaignLimits &limits, const ExperimentalRules &rules) {
    World world = start.world;
    CampaignBranch branch(world, rules);
    auto &state = CampaignCommandState(world);
    auto selections = start.previous;
    std::array<unsigned, Teams> switches{};
    const auto initial = Living(world);
    auto trackers = std::array{
        Track(start, field, 0, RequiredEnemy(Observe(world, 0)), limits.horizon),
        Track(start, field, 1, RequiredEnemy(Observe(world, 1)), limits.horizon),
    };
    const auto mission = MissionNames[unsigned(field.mission)];
    auto next = CheckpointSeconds.begin();
    const auto last = checkpoints ? std::ranges::upper_bound(CheckpointSeconds, limits.horizon / TicksPerSecond) : next;
    DuelActivity activity;
    auto *record_activity = activity_out && next != last ? &activity : nullptr;
    const auto write_checkpoint = [&](Tick seconds, const DuelResult &result) {
        WriteCheckpoint(*checkpoints, episode, mission, seconds, result, switches);
        if (activity_out)
            WriteActivity(*activity_out, episode, mission, seconds, start.world.tick, world, result.survivors, activity);
    };
    while (world.tick - start.world.tick < limits.horizon && world.outcome == BattleOutcome::Running) {
        const auto elapsed = world.tick - start.world.tick;
        if (elapsed % DecisionInterval == 0)
            for (size_t team = 0; team < Teams; ++team)
                Reconsider(world, team, field, policies[team], selections[team], switches[team],
                           limits.max_switches, trackers[team]);
        branch.StepBattle(world, state, navigation, record_activity);
        const auto after_step = world.tick - start.world.tick;
        if (after_step % TicksPerSecond == 0 || world.outcome != BattleOutcome::Running)
            for (auto &tracker : trackers)
                tracker.Observe(world);
        if (next != last && after_step == *next * TicksPerSecond) {
            write_checkpoint(*next, SummarizeDuel(world));
            if (++next == last)
                record_activity = nullptr;
        }
    }
    const auto result = SummarizeDuel(world);
    // A duel that ends between checkpoints keeps its final state at later checkpoints.
    for (; next != last; ++next)
        write_checkpoint(*next, result);
    const auto &[winner, outcome, survivors] = result;
    if (resolution)
        *resolution << episode << ',' << mission << ',' << double(world.tick - start.world.tick) / TicksPerSecond
                    << ',' << outcome << ',' << winner << ',' << ResolutionReason(result, branch.rout_resolution)
                    << ',' << branch.recoveries << '\n';
    out << episode << ',' << mission << ',' << winner
        << ',' << trackers[0].Finish(world).mission_score << ',' << trackers[1].Finish(world).mission_score
        << ',' << LossTrade(initial, survivors, 0) << ',' << LossTrade(initial, survivors, 1)
        << ',' << survivors[0] << ',' << survivors[1] << ',' << switches[0] << ',' << switches[1] << ',' << outcome << '\n';
}

using AuditPolicies = std::array<Policy, 4>;

void RunAudit(std::ostream &out, const DecisionStart &start, const Battlefield &field, uint64_t episode,
              const AuditPolicies &policies) {
    const auto situation = Observe(start.world, 0);
    const auto commander = HasCommander(start.world, 0);
    out << episode << ',' << MissionNames[unsigned(field.mission)] << ',' << Eligible(situation, commander)
        << ',' << situation.own.living << ',' << situation.own.panic << ',' << commander;
    for (const auto &policy : policies) {
        const auto choice = policy.Choose(start.world, 0, field, situation, start.previous[0]);
        out << ',' << ActionNames[unsigned(choice.action)];
    }
    out << '\n';
}

uint64_t ParseInteger(std::string_view text) {
    uint64_t result{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), result);
    if (error != std::errc{} || end != text.data() + text.size())
        throw std::invalid_argument("Expected a nonnegative integer.");
    return result;
}

} // namespace

int main(int argc, char **argv) {
    try {
        std::filesystem::path output;
        std::optional<uint64_t> episodes, seed;
        std::optional<std::array<Policy, Teams>> duel;
        std::optional<Policy> continuation;
        std::optional<AuditPolicies> audit;
        CampaignLimits limits;
        ExperimentalRules rules;
        bool write_checkpoints = false;
        bool write_activity = false;
        bool field_trials = false;
        bool field_duel = false;
        for (int i = 1; i < argc;) {
            const std::string_view name = argv[i];
            bool *flag = nullptr;
            if (name == "--checkpoints")
                flag = &write_checkpoints;
            else if (name == "--field")
                flag = &field_trials;
            else if (name == "--activity")
                flag = &write_activity;
            else if (name == "--bounded-field")
                flag = &rules.bounded_field;
            else if (name == "--recover-attack")
                flag = &rules.recover_attack;
            else if (name == "--rout-victory")
                flag = &rules.rout_victory;
            if (flag) {
                *flag = true;
                ++i;
                continue;
            }
            if (i + 1 >= argc)
                throw std::invalid_argument("Missing value for " + std::string(name));
            if (name == "--duel" || name == "--field-duel") {
                if (i + 2 >= argc || duel)
                    throw std::invalid_argument(std::string(name) + " needs the left and right policies once.");
                duel.emplace(std::array{Policy(argv[i + 1]), Policy(argv[i + 2])});
                field_duel = name == "--field-duel";
                i += 3;
                continue;
            }
            if (name == "--out")
                output = argv[i + 1];
            else if (name == "--episodes")
                episodes = ParseInteger(argv[i + 1]);
            else if (name == "--seed")
                seed = ParseInteger(argv[i + 1]);
            else if (name == "--horizon-seconds") {
                const auto seconds = ParseInteger(argv[i + 1]);
                if (!seconds || seconds > std::numeric_limits<unsigned>::max())
                    throw std::invalid_argument("--horizon-seconds is outside the supported positive integer range.");
                limits.horizon = seconds * TicksPerSecond;
            } else if (name == "--max-switches") {
                const auto switches = ParseInteger(argv[i + 1]);
                if (switches > std::numeric_limits<unsigned>::max())
                    throw std::invalid_argument("--max-switches is outside the supported nonnegative integer range.");
                limits.max_switches = static_cast<unsigned>(switches);
            } else if (name == "--continue-with" && !continuation)
                continuation.emplace(argv[i + 1]);
            else if (name == "--audit" && !audit) {
                const std::filesystem::path models = argv[i + 1];
                audit.emplace(AuditPolicies{Policy((models / "A.json").string()), Policy((models / "B.json").string()),
                                            Policy((models / "C.json").string()), Policy((models / "D.json").string())});
            } else
                throw std::invalid_argument("Unknown option: " + std::string(name));
            i += 2;
        }
        if (field_trials && (duel || audit || write_checkpoints || write_activity || rules.Enabled()))
            throw std::invalid_argument("--field has its own hierarchy and resolution and cannot be combined with legacy modes.");
        if (field_duel && (write_checkpoints || write_activity || rules.Enabled()))
            throw std::invalid_argument("--field-duel cannot be combined with legacy duel options.");
        if (write_activity && (!duel || !write_checkpoints))
            throw std::invalid_argument("--activity requires --duel and --checkpoints.");
        if (write_checkpoints && !duel)
            throw std::invalid_argument("--checkpoints requires --duel.");
        if (output.empty() || !episodes || *episodes == 0 || !seed || (duel && continuation) ||
            (audit && (duel || continuation))) {
            std::cerr << "Usage: battle_regiment_campaign --out DIR --episodes N --seed S"
                         " [--duel LEFT RIGHT [--checkpoints [--activity]] | --field-duel LEFT RIGHT"
                         " | --continue-with POLICY | --audit MODEL_DIR]"
                         " [--field] [--bounded-field] [--recover-attack] [--rout-victory]"
                         " [--horizon-seconds N (default 600)] [--max-switches N (default 30)]\n";
            return 2;
        }

        std::filesystem::create_directories(output);
        const FlatNavigationService navigation;
        if (field_duel) {
            std::ofstream duels(output / "field-duels.jsonl", std::ios::binary);
            duels.exceptions(std::ios::failbit | std::ios::badbit);
            RunFieldDuels(duels, *episodes, *seed, navigation, limits, *duel);
            duels.close();
            return 0;
        }
        const auto filename = audit ? "audit.csv" : duel ? "duels.csv" : "trials.csv";
        std::ofstream out(output / filename, std::ios::binary);
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out.imbue(std::locale::classic());
        out << std::setprecision(std::numeric_limits<double>::max_digits10);
        if (audit)
            out << "episode,mission,eligible,own_living,panic,commander,A,B,C,D\n";
        else if (duel)
            WriteDuelsHeader(out);
        else
            WriteTrialsHeader(out);
        if (field_trials) {
            std::ofstream manifest(output / "manifest.jsonl", std::ios::binary);
            manifest.exceptions(std::ios::failbit | std::ios::badbit);
            const auto counts = RunField(out, manifest, *episodes, *seed, navigation, limits,
                                         continuation ? &*continuation : nullptr,
                                         continuation ? continuation->Identity() : "frozen");
            std::ofstream summary(output / "summary.json", std::ios::binary);
            summary.exceptions(std::ios::failbit | std::ios::badbit);
            summary << nlohmann::json{
                {"schema_version", 1}, {"complete_forks", counts.complete_forks},
                {"incomplete_forks", counts.incomplete_forks},
                {"unsupported_support_forks", counts.unsupported_support_forks},
                {"no_alternative_forks", counts.no_alternative_forks}, {"inactive_chains", counts.inactive_chains}
            }.dump(2) << '\n';
            summary.close();
            manifest.close();
            out.close();
            return 0;
        }
        std::ofstream checkpoints;
        std::ofstream resolution;
        if (write_checkpoints) {
            checkpoints.exceptions(std::ios::failbit | std::ios::badbit);
            checkpoints.open(output / "checkpoints.csv", std::ios::binary);
            checkpoints.imbue(std::locale::classic());
            checkpoints << "episode,mission,seconds,winner,outcome,left_alive,right_alive,left_switches,right_switches\n";
            if (rules.Enabled()) {
                resolution.exceptions(std::ios::failbit | std::ios::badbit);
                resolution.open(output / "resolution.csv", std::ios::binary);
                resolution.imbue(std::locale::classic());
                resolution << std::fixed << std::setprecision(2)
                           << "episode,mission,elapsed_seconds,outcome,winner,reason,recoveries\n";
            }
        }
        std::ofstream activity;
        std::ofstream regiments;
        if (write_activity) {
            activity.exceptions(std::ios::failbit | std::ios::badbit);
            activity.open(output / "activity.csv", std::ios::binary);
            activity.imbue(std::locale::classic());
            activity << "episode,mission,seconds,attacks_launched,hits,deaths,last_attack_seconds,last_death_seconds"
                        ",left_alive,right_alive,left_panicking_alive,right_panicking_alive"
                        ",left_regiments_with_direct_enemy,right_regiments_with_direct_enemy,nearest_opposition_m\n";
            regiments.exceptions(std::ios::failbit | std::ios::badbit);
            regiments.open(output / "regiments.csv", std::ios::binary);
            regiments.imbue(std::locale::classic());
            regiments << "episode,mission,seconds,side,role,regiment_id,alive,panic,has_commander,direct_enemy_count"
                         ",fsm_state,assignment_type,regiment_order,regiment_order_status,ai_action,melee_engaged"
                         ",ranged_alive,ranged_with_ammo\n";
        }
        const DuelActivityOutput activity_output{activity, regiments};
        for (uint64_t episode = 0; episode < *episodes; ++episode) {
            const auto split = EpisodeSplit(episode);
            if (audit && split != Split::Test)
                continue;
            const auto episode_seed = MixSeed(*seed + episode + 0x9e3779b97f4a7c15ULL);
            const auto field = MakeBattlefield(episode, episode_seed, split);
            const auto start = StartAtDecision(field, episode_seed, navigation);
            if (audit)
                RunAudit(out, start, field, episode, *audit);
            else if (duel)
                RunDuel(out, write_checkpoints ? &checkpoints : nullptr, write_activity ? &activity_output : nullptr,
                        resolution.is_open() ? &resolution : nullptr, start, field, episode, navigation, *duel,
                        limits, rules);
            else
                RunTrials(out, start, field, episode, split, navigation, continuation ? &*continuation : nullptr,
                          limits, rules);
        }
        if (write_checkpoints)
            checkpoints.close();
        if (resolution.is_open())
            resolution.close();
        if (write_activity) {
            activity.close();
            regiments.close();
        }
        out.close();
    } catch (const std::exception &error) {
        std::cerr << "battle_regiment_campaign: " << error.what() << '\n';
        return 1;
    }
}
