#include "battle/Simulation.h"
#include "battle/command/Services.h"
#include "json.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>
#include <stdexcept>
#include <string_view>

namespace {

using namespace battle;
namespace command = battle::command;
using Json = nlohmann::json;

constexpr RegimentId Friendly{1}, Enemy{2};
constexpr command::NodeId Parent{1}, OfficerNode{2};
constexpr OfficerId PilotOfficer{1};
constexpr Tick Horizon = 480; // Twenty-four seconds at the normal 50 ms simulation tick.
constexpr Tick ReplayInterval = 30;

enum class Split : unsigned { Train, Validation, Test };
constexpr std::array<std::string_view, 3> SplitNames{"train", "val", "test"};

constexpr std::array<std::string_view, 5> ActionNames{"fsm", "hold", "attack", "flank", "withdraw"};

uint64_t MixSeed(uint64_t seed) {
    // SplitMix64's output permutation maps successive episode inputs to distinct seeds.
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

Scenario MakeScenario(uint64_t seed, Split split) {
    // Use the ordinary Napoleonic musket profile in a small encounter between two foot regiments.
    // These disjoint deployment families hold out both diagonal approaches from training.
    auto sample = [seed](float lo, float hi) mutable {
        seed += 0x9e3779b97f4a7c15ULL;
        const float fraction = float(MixSeed(seed) >> 40) / 16777216.f;
        return lo + (hi - lo) * fraction;
    };
    float forward = sample(10.f, 31.f);
    float lateral = sample(-7.f, 7.f);
    if (split == Split::Validation)
        lateral = sample(10.f, 18.f);
    if (split == Split::Test)
        lateral = sample(-18.f, -10.f);

    Scenario scenario;
    scenario.rules.local_melee = true;
    scenario.rules.adaptive_battle = true;
    scenario.rules.regiment_tactics = true;
    scenario.rules.linear_infantry = true;
    scenario.rules.mixed_rank_tactics = true;
    scenario.rules.sustained_melee = true;
    const auto add = [&](RegimentId id, int team, Pose pose) {
        const auto count = unsigned(sample(7.f, 15.f));
        const auto musket_count = unsigned(sample(2.f, float(count)));
        const auto ammunition = unsigned(sample(2.f, 9.f));
        RegimentSpec regiment;
        regiment.id = id;
        regiment.team = team;
        regiment.pose = pose;
        regiment.formation = {(count + 1) / 2, 1.1f, .25f};
        regiment.speed = 3.2f;
        regiment.initial_morale = sample(.65f, 1.f);
        regiment.initial_fatigue = sample(0.f, .2f);
        regiment.rally_point = pose.position - Forward(pose.yaw) * 16.f;
        scenario.regiments.push_back(regiment);

        for (unsigned i = 0; i < count; ++i) {
            UnitSpec unit;
            unit.id = {id.value * 100 + i + 1};
            unit.regiment = id;
            unit.pose = pose;
            unit.health = 21.f;
            unit.speed = 3.8f;
            unit.weapon = {3.9f, 1.97f, 21, 4, 20.f, .8f};
            if (i > 0 && i <= musket_count) {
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
    };

    const float bearing = std::atan2(lateral, forward);
    add(Friendly, 0, {{0, 0, 0}, bearing + sample(-.55f, .55f)});
    add(Enemy, 1, {{forward, lateral, 0}, bearing + Pi + sample(-.55f, .55f)});

    // The vacant group establishes the parent required by the regiment hierarchy.
    auto &hierarchy = scenario.command_setup.emplace().hierarchy;
    command::CommandNode parent;
    parent.id = Parent;
    parent.level = command::Level::Group;
    parent.children.push_back(OfficerNode);
    hierarchy.nodes.push_back(parent);

    command::CommandNode officer;
    officer.id = OfficerNode;
    officer.parent = Parent;
    officer.level = command::Level::Regiment;
    officer.commander = PilotOfficer;
    officer.regiment = Friendly;
    hierarchy.nodes.push_back(officer);

    command::OfficerProfile profile;
    profile.officer = PilotOfficer;
    profile.initiative = 1.f;
    profile.aggression = sample(.3f, .9f);
    profile.caution = sample(0.f, .4f);
    profile.discipline = .8f;
    profile.command_radius_m = 60.f;
    profile.reevaluation_ticks = 20;
    profile.minimum_commitment_ticks = 20;
    hierarchy.officers.push_back(profile);
    return scenario;
}

struct Candidate {
    std::string_view name;
    std::optional<command::CommandTask> task;
};

std::array<Candidate, 5> Candidates(const command::LocalSituation &situation,
                                    const command::KnownContact &enemy) {
    using command::TaskKind;
    const auto own = situation.own.pose.position;
    const auto target = enemy.estimated_pose;
    const auto flank = target.position - Right(target.yaw) * 15.f - Forward(target.yaw) * 3.f;

    const auto assignment = [&](TaskKind action, Vec3 destination, RegimentId target_regiment = {}) {
        command::CommandTask task;
        task.issuer = Parent;
        task.recipient = OfficerNode;
        task.action = action;
        task.intent.objective_position = destination;
        task.intent.objective_radius_m = 1.5f;
        task.intent.target_regiment = target_regiment;
        task.authority.may_pursue = bool(target_regiment);
        return task;
    };
    auto flank_task = assignment(TaskKind::Flank, flank, enemy.regiment);
    const auto facing = target.position - flank;
    flank_task.intent.flank_waypoint = Pose{flank, std::atan2(facing.y, facing.x)};

    return {{
        {ActionNames[0], {}},
        {ActionNames[1], assignment(TaskKind::HoldArea, own)},
        {ActionNames[2], assignment(TaskKind::Attack, target.position, enemy.regiment)},
        {ActionNames[3], flank_task},
        {ActionNames[4], assignment(TaskKind::Withdraw, situation.rally_point)},
    }};
}

struct Headcounts {
    unsigned own{}, enemy{};
};

Headcounts Living(const World &world) {
    Headcounts counts;
    for (const auto &unit : world.units) {
        if (!unit.alive)
            continue;
        if (unit.regiment == Friendly)
            ++counts.own;
        else
            ++counts.enemy;
    }
    return counts;
}

Json Frame(const World &world) {
    const auto counts = Living(world);
    Json centers = Json::array();
    for (const auto &regiment : world.regiments) {
        const auto position = regiment.pose.position;
        // Limit replay precision to centimetres to keep the visual data compact.
        const auto round = [](float meters) { return std::round(double(meters) * 100.) / 100.; };
        centers.push_back(Json::array({regiment.team, round(position.x), round(position.y),
                                       regiment.team == 0 ? counts.own : counts.enemy}));
    }
    return {{"t", world.tick}, {"units", std::move(centers)}};
}

const command::NodeRuntime &PilotRuntime(const World &world) {
    const auto &nodes = world.command_state->nodes;
    const auto found = std::ranges::find(nodes, OfficerNode, &command::NodeRuntime::node);
    if (found == nodes.end())
        throw std::runtime_error("Regiment decision node is missing.");
    return *found;
}

void RunEpisode(std::ostream &trials, std::ostream &replays, uint64_t episode, uint64_t seed) {
    const auto split = EpisodeSplit(episode);
    auto created = CreateWorld(MakeScenario(seed, split), seed);
    if (!created)
        throw std::runtime_error("BattleCore rejected the trial scenario: " + created.diagnostics.front().message);
    auto &start = created.value;
    for (auto &runtime : start.command_state->nodes)
        runtime.schedule.next_think_tick = runtime.node == Parent ? Horizon + 1 : start.tick;
    if (PilotRuntime(start).schedule.next_think_tick != start.tick)
        throw std::runtime_error("The regiment has no decision scheduled at trial start.");

    const auto observed = command::BuildSituation(start, start.command_state->hierarchy, OfficerNode, start.tick);
    if (!observed.value)
        throw std::runtime_error("BattleCore rejected regiment observation.");
    const auto &situation = *observed.value;
    const auto known = std::ranges::find(situation.contacts, Enemy, &command::KnownContact::regiment);
    if (known == situation.contacts.end())
        throw std::runtime_error("The enemy regiment is not visible at the decision point.");

    const auto &own = situation.own;
    const auto position = own.pose.position;
    const auto offset = known->estimated_pose.position - position;
    const auto forward = Forward(own.pose.yaw);
    const auto right = Right(own.pose.yaw);
    const auto enemy_forward = Forward(known->estimated_pose.yaw);
    const auto &profile = start.command_state->hierarchy.officers.front();
    const auto initial = Living(start);
    unsigned marksmen = 0, ammunition = 0;
    for (const auto &unit : start.units) {
        if (unit.regiment == Friendly && UsesGunpowder(unit.ranged_weapon)) {
            ++marksmen;
            ammunition += unit.ammunition_remaining;
        }
    }

    const GridNavigationService navigation(start.scenario.obstacles, 1.f, 128, 128, {-64, -64, 0});
    const auto candidates = Candidates(situation, *known);
    for (size_t action = 0; action < candidates.size(); ++action) {
        const auto &candidate = candidates[action];
        World world = start;
        Json frames = Json::array({Frame(world)});
        command::TaskId task_id;
        if (candidate.task) {
            const auto submitted = command::SubmitTask(world, *candidate.task);
            if (!submitted.value)
                throw std::runtime_error("BattleCore rejected a legal trial order: " +
                                         std::string(submitted.reason));
            task_id = *submitted.value;
        }

        while (world.tick < Horizon && world.outcome == BattleOutcome::Running) {
            // Exercise the regiment in isolation. Reports to the vacant parent must not wake
            // its group FSM, which would otherwise send an automatic fallback hold assignment.
            for (auto &node : world.command_state->nodes)
                if (node.node == Parent)
                    node.schedule.next_think_tick = Horizon + 1;
            for (auto &message : world.command_state->communications.messages)
                if (message.recipient == Parent && message.delivery_tick <= world.tick)
                    message.delivery_tick = Horizon + 1;
            if (!Step(world, {}, {}, navigation))
                throw std::runtime_error("BattleCore rejected a trial step.");
            const auto &runtime = PilotRuntime(world);
            if (std::ranges::any_of(runtime.orders, [task_id](const auto &order) { return order.id != task_id; }))
                throw std::runtime_error("An unrelated assignment reached the pilot regiment.");
            if (world.tick == start.tick + 1) {
                const auto &memory = runtime.memory;
                if (memory.recent_decisions.empty())
                    throw std::runtime_error("The regiment FSM did not evaluate the trial decision.");
                if (memory.active_task != task_id)
                    throw std::runtime_error("The regiment did not select the expected trial order.");
            }
            if (world.tick % ReplayInterval == 0 || world.outcome != BattleOutcome::Running)
                frames.push_back(Frame(world));
        }

        const auto survivors = Living(world);
        const double own_losses = 1. - double(survivors.own) / initial.own;
        const double enemy_losses = 1. - double(survivors.enemy) / initial.enemy;
        const double utility = enemy_losses - own_losses;
        // An actual victory takes precedence. At the horizon the side with more live figures
        // leads, while a tied headcount or a BattleCore draw is scored as zero.
        const bool win = world.outcome == BattleOutcome::Victory ? world.winner_team == 0 :
            world.outcome == BattleOutcome::Running && survivors.own > survivors.enemy;
        const auto destination = candidate.task ? candidate.task->intent.objective_position - position : Vec3{};

        trials << SplitNames[unsigned(split)] << ',' << episode << ',' << candidate.name << ','
               << !candidate.task << ',' << utility << ',' << survivors.own << ',' << survivors.enemy << ',' << win
               << ',' << own.living << ',' << own.morale.value_or(0.f) << ',' << own.fatigue.value_or(0.f)
               << ',' << own.cohesion.value_or(0.f) << ',' << marksmen << ',' << ammunition
               << ',' << known->estimated_strength.value_or(0.f) << ',' << Dot(offset, forward)
               << ',' << Dot(offset, right) << ',' << Dot(enemy_forward, forward) << ',' << Dot(enemy_forward, right)
               << ',' << profile.aggression << ',' << profile.caution;
        for (size_t kind = 0; kind < candidates.size(); ++kind)
            trials << ',' << (action == kind);
        trials << ',' << Dot(destination, forward) << ',' << Dot(destination, right) << '\n';
        replays << Json{{"episode", episode}, {"action", candidate.name}, {"frames", std::move(frames)}}.dump()
                << '\n';
    }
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
        for (int i = 1; i + 1 < argc; i += 2) {
            const std::string_view name = argv[i];
            if (name == "--out")
                output = argv[i + 1];
            else if (name == "--episodes")
                episodes = ParseInteger(argv[i + 1]);
            else if (name == "--seed")
                seed = ParseInteger(argv[i + 1]);
            else
                throw std::invalid_argument("Unknown option: " + std::string(name));
        }
        if (argc != 7 || output.empty() || !episodes || *episodes == 0 || !seed) {
            std::cerr << "Usage: battle_regiment_pilot --out DIR --episodes N --seed S\n";
            return 2;
        }

        std::filesystem::create_directories(output);
        std::ofstream trials(output / "trials.csv", std::ios::binary);
        std::ofstream replays(output / "replays.jsonl", std::ios::binary);
        trials.exceptions(std::ios::failbit | std::ios::badbit);
        replays.exceptions(std::ios::failbit | std::ios::badbit);
        trials.imbue(std::locale::classic());
        trials << std::setprecision(std::numeric_limits<double>::max_digits10);
        trials << "split,episode,action,baseline,utility,own_alive,enemy_alive,win"
                  ",f_state_own_living,f_state_morale,f_state_fatigue,f_state_cohesion"
                  ",f_state_muskets,f_state_ammunition,f_state_enemy_estimated_living"
                  ",f_state_enemy_forward_m,f_state_enemy_right_m,f_state_enemy_facing_forward"
                  ",f_state_enemy_facing_right,f_state_officer_aggression,f_state_officer_caution"
                  ",f_action_fsm,f_action_hold,f_action_attack,f_action_flank,f_action_withdraw"
                  ",f_action_destination_forward_m,f_action_destination_right_m\n";
        for (uint64_t episode = 0; episode < *episodes; ++episode)
            RunEpisode(trials, replays, episode, MixSeed(*seed + episode + 0x9e3779b97f4a7c15ULL));
        trials.close();
        replays.close();
    } catch (const std::exception &error) {
        std::cerr << "battle_regiment_pilot: " << error.what() << '\n';
        return 1;
    }
}
