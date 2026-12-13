#pragma once

#include "battle/Officers.h"
#include "battle/Simulation.h"
#include "battle/command/Services.h"

#include <algorithm>
#include <array>

namespace campaign::field {
using namespace battle;
namespace command = battle::command;

inline constexpr size_t GroupsPerArmy = 2;
inline constexpr size_t RegimentsPerGroup = 2;
inline constexpr size_t RegimentsPerArmy = GroupsPerArmy * RegimentsPerGroup;
inline constexpr std::array<Tick, 9> DecisionSeconds{15, 30, 45, 60, 120, 180, 300, 450, 600};

inline command::NodeId Army(size_t team) { return {13 + team}; }
inline command::NodeId Group(size_t team, size_t index) { return {9 + team * GroupsPerArmy + index}; }
inline RegimentId Regiment(size_t team, size_t index) { return {1 + team * RegimentsPerArmy + index}; }

inline void AddOfficer(Scenario &scenario, command::CommandHierarchy &hierarchy,
                       command::CommandNode &node, UnitId unit, bool staff) {
    node.commander = {node.id.value};
    OfficerSpec officer;
    officer.id = node.commander;
    officer.unit = unit;
    officer.lead_dist = 30.f;
    officer.lead_skill = .85f;
    scenario.officers.push_back(officer);
    command::OfficerProfile profile;
    profile.officer = officer.id;
    profile.tactical_skill = .8f;
    profile.initiative = .9f;
    profile.aggression = .75f;
    profile.caution = .35f;
    profile.discipline = .85f;
    profile.leadership = .9f;
    profile.command_radius_m = staff ? 155.f : 95.f;
    profile.reevaluation_ticks = staff ? 60 : 40;
    profile.minimum_commitment_ticks = 40;
    hierarchy.officers.push_back(profile);
    hierarchy.nodes.push_back(node);
}

inline void AddStaff(Scenario &scenario, command::CommandHierarchy &hierarchy,
                     command::CommandNode &node, Pose pose) {
    UnitSpec staff;
    staff.id = {node.id.value * 100 + 1};
    staff.independent_team = node.team;
    staff.pose = pose;
    staff.health = 60.f;
    scenario.units.push_back(staff);
    AddOfficer(scenario, hierarchy, node, staff.id, true);
}

inline Scenario MakeScenario(float bearing, float depth, float frontage, size_t defender,
                             command::TaskKind defensive_mission) {
    Scenario scenario;
    scenario.rules.local_melee = true;
    scenario.rules.adaptive_battle = true;
    scenario.rules.regiment_tactics = true;
    scenario.rules.linear_infantry = true;
    scenario.rules.mixed_rank_tactics = true;
    scenario.rules.sustained_melee = true;
    scenario.rules.rally_safe_radius_m = 12.f;
    scenario.rules.individual_rout = true;
    scenario.field_bounds = TerrainFieldBounds{180.f, 180.f};
    auto &setup = scenario.command_setup.emplace();
    const auto axis = Forward(bearing);
    const auto across = Right(bearing);
    const auto objective = axis * (defender == 0 ? -depth * .55f : depth * .55f);
    scenario.objective = ScenarioObjective{objective, 10.f, int32_t(defender)};
    for (size_t team = 0; team < 2; ++team) {
        const auto forward = axis * (team == 0 ? 1.f : -1.f);
        const auto yaw = bearing + (team ? Pi : 0.f);
        const bool attacking = team != defender;
        command::CommandNode army;
        army.id = Army(team);
        army.team = int32_t(team);
        army.level = command::Level::Army;
        for (size_t group = 0; group < GroupsPerArmy; ++group)
            army.children.push_back(Group(team, group));
        AddStaff(scenario, setup.hierarchy, army, {forward * -(depth + 12.f), yaw});

        command::CommandTask mission;
        mission.recipient = army.id;
        mission.action = attacking ? command::TaskKind::Attack : defensive_mission;
        mission.intent.objective_position = objective;
        mission.intent.objective_radius_m = 18.f;
        mission.authority.initiative = command::InitiativePolicy::WithinIntent;
        if (attacking) {
            mission.authority.may_change_target = true;
            mission.authority.may_pursue = true;
            mission.authority.may_break_formation = true;
            mission.authority.pursuit_limit_m = 62.f;
        }
        setup.missions.push_back(mission);

        for (size_t group = 0; group < GroupsPerArmy; ++group) {
            command::CommandNode wing;
            wing.id = Group(team, group);
            wing.parent = army.id;
            wing.team = army.team;
            wing.level = command::Level::Group;
            wing.sector_role = group == 0 ? command::SectorRole::Center : command::SectorRole::Reserve;
            const auto group_center = across * (group == 0 ? 0.f : -frontage * 1.8f) -
                forward * (depth + (group == 0 ? 0.f : 24.f));
            for (size_t rank = 0; rank < RegimentsPerGroup; ++rank)
                wing.children.push_back({Regiment(team, group * RegimentsPerGroup + rank).value});
            AddStaff(scenario, setup.hierarchy, wing, {group_center - forward * 5.f, yaw});
            for (size_t rank = 0; rank < RegimentsPerGroup; ++rank) {
                const auto id = Regiment(team, group * RegimentsPerGroup + rank);
                const unsigned strength = (attacking ? 28u : 22u) + 2u * unsigned(rank);
                RegimentSpec regiment;
                regiment.id = id;
                regiment.team = wing.team;
                regiment.pose = {group_center + across * (rank == 0 ? -frontage * .45f : frontage * .55f), yaw};
                regiment.formation = {strength / 3, 1.35f, .35f};
                regiment.speed = attacking ? 1.6f : 1.5f;
                regiment.rally_point = regiment.pose.position - forward * 24.f;
                scenario.regiments.push_back(regiment);
                for (unsigned i = 0; i < strength; ++i) {
                    UnitSpec unit;
                    unit.id = {id.value * 100 + i + 1};
                    unit.regiment = id;
                    unit.pose = regiment.pose;
                    unit.health = 35.f;
                    unit.speed = 2.8f;
                    unit.weapon = {3.8f, 1.95f, 19, 8, 15.f, .75f};
                    if (i > 0 && i < strength * 2 / 3) {
                        unit.ranged_weapon = RangedWeapon::Musket;
                        unit.archer = true;
                        unit.weapon = {14.f, 75.f, 180, 18, 320.f, .62f};
                        unit.ammunition = 12;
                        unit.kneeling_fire = true;
                    }
                    scenario.units.push_back(unit);
                }
                command::CommandNode leaf;
                leaf.id = {id.value};
                leaf.parent = wing.id;
                leaf.team = wing.team;
                leaf.regiment = id;
                leaf.level = command::Level::Regiment;
                leaf.sector_role = rank == 0 ? command::SectorRole::Center : command::SectorRole::RightFlank;
                AddOfficer(scenario, setup.hierarchy, leaf, {id.value * 100 + 1}, false);
            }
        }
    }
    return scenario;
}

inline void Resolve(World &world) {
    if (world.outcome != BattleOutcome::Running)
        return;
    struct Strength { uint64_t initial{}, living{}, ready{}; bool can_rally{}, rallying{}; };
    std::array<Strength, 2> teams{};
    for (const auto &regiment : world.regiments) {
        auto &strength = teams.at(regiment.team);
        strength.initial += regiment.initial_count;
        strength.living += regiment.units.size();
        if (!regiment.panic)
            strength.ready += regiment.units.size();
        else if (!regiment.units.empty() && !regiment.cannot_rally) {
            strength.can_rally = true;
            strength.rallying |= regiment.order && regiment.order->type == OrderType::Rally &&
                regiment.order->status == OrderStatus::Active;
        }
    }
    const auto defeated = [](const Strength &team) {
        return team.initial && (team.living * 50 <= team.initial ||
            (team.living && !team.ready &&
             (!team.can_rally || (!team.rallying && team.living * 5 <= team.initial))));
    };
    const bool left = defeated(teams[0]), right = defeated(teams[1]);
    if (left || right) {
        world.outcome = left && right ? BattleOutcome::Draw : BattleOutcome::Victory;
        world.winner_team = left && !right ? 1 : 0;
    }
}

inline const command::NodeRuntime *Runtime(const command::CommandState &state, command::NodeId node) {
    const auto found = std::ranges::find(state.nodes, node, &command::NodeRuntime::node);
    return found == state.nodes.end() ? nullptr : &*found;
}

inline const command::CommandTask *ActiveTask(const command::NodeRuntime *runtime, Tick tick) {
    if (!runtime)
        return nullptr;
    const auto task = std::ranges::find(runtime->orders, runtime->memory.active_task, &command::CommandTask::id);
    if (task == runtime->orders.end() || task->status != command::TaskStatus::Active ||
        !task->received_tick || (task->expiry_tick && *task->expiry_tick <= tick))
        return nullptr;
    if (task->duration_ticks) {
        const auto origin = task->duration_origin == command::DurationOrigin::Created
            ? task->created_tick : *task->received_tick;
        if (tick >= origin && tick - origin >= *task->duration_ticks)
            return nullptr;
    }
    return &*task;
}

inline bool LiveCommander(const World &world, const command::CommandNode &node) {
    const auto officer = std::ranges::find(world.officers, node.commander, &OfficerSpec::id);
    const auto *unit = officer == world.officers.end() ? nullptr : FindUnit(world, officer->unit);
    return unit && unit->alive;
}

inline bool ExternalOrder(const World &world, const RegimentState &regiment, OrderId own_order) {
    const auto *controlled = FindUnit(world, world.controlled);
    if (regiment.following_officer || (controlled && controlled->alive && controlled->regiment == regiment.id))
        return true;
    if (regiment.order && (regiment.order->id != own_order || regiment.order->player_direct) &&
        (regiment.order->status == OrderStatus::Active ||
         (regiment.order->player_direct && regiment.order->status == OrderStatus::Completed)))
        return true;
    return std::ranges::any_of(world.pending_orders, [&](const auto &order) {
        return order.recipient == regiment.id && (order.id != own_order || order.player_direct) &&
            order.status == OrderStatus::Pending;
    });
}

struct Chain {
    const command::CommandNode *leaf{}, *group{}, *army{};
    const command::CommandTask *assignment{}, *group_task{}, *army_task{};
    const command::NodeRuntime *leaf_runtime{}, *group_runtime{}, *army_runtime{};
    const RegimentState *regiment{};
};

inline RegimentId SupportTarget(const World &world, const Chain &chain) {
    if (!world.command_state)
        return {};
    const auto &hierarchy = world.command_state->hierarchy;
    const auto &intent = chain.assignment->intent;
    const command::CommandNode *target = nullptr;
    if (intent.target_command) {
        target = command::FindNode(hierarchy, intent.target_command);
        if (!target || (intent.target_regiment && target->regiment != intent.target_regiment))
            return {};
    } else if (intent.target_regiment) {
        for (const auto child : chain.group->children)
            if (const auto *node = command::FindNode(hierarchy, child);
                node && node->regiment == intent.target_regiment)
                target = node;
    }
    if (!target || target->level != command::Level::Regiment || target->id == chain.leaf->id ||
        target->team != chain.leaf->team || target->parent != chain.group->id ||
        std::ranges::find(chain.group->children, target->id) == chain.group->children.end())
        return {};
    const auto *ally = FindRegiment(world, target->regiment);
    return ally && ally->team == chain.leaf->team && !ally->units.empty() && !ally->panic ? ally->id : RegimentId{};
}

template <typename Trial, typename Choices, typename Evaluate>
std::optional<std::vector<Trial>> EvaluateCompleteFork(const Choices &choices, Evaluate evaluate) {
    std::vector<Trial> trials;
    trials.reserve(choices.size());
    for (const auto &choice : choices) {
        auto trial = evaluate(choice);
        if (!trial.applied)
            return std::nullopt;
        trials.push_back(std::move(trial));
    }
    return trials;
}

inline std::optional<Chain> ReadChain(const World &world, command::NodeId actor) {
    if (!world.command_state || world.outcome != BattleOutcome::Running)
        return {};
    const auto &state = *world.command_state;
    Chain chain;
    chain.leaf = command::FindNode(state.hierarchy, actor);
    if (!chain.leaf || chain.leaf->level != command::Level::Regiment || !LiveCommander(world, *chain.leaf))
        return {};
    chain.regiment = FindRegiment(world, chain.leaf->regiment);
    if (!chain.regiment || chain.regiment->units.empty() || chain.regiment->panic || chain.regiment->melee_engaged)
        return {};
    chain.group = command::FindNode(state.hierarchy, chain.leaf->parent);
    if (!chain.group || chain.group->level != command::Level::Group || !LiveCommander(world, *chain.group))
        return {};
    chain.army = command::FindNode(state.hierarchy, chain.group->parent);
    if (!chain.army || chain.army->level != command::Level::Army || !LiveCommander(world, *chain.army))
        return {};
    chain.leaf_runtime = Runtime(state, actor);
    chain.group_runtime = Runtime(state, chain.group->id);
    chain.army_runtime = Runtime(state, chain.army->id);
    chain.assignment = ActiveTask(chain.leaf_runtime, world.tick);
    chain.group_task = ActiveTask(chain.group_runtime, world.tick);
    chain.army_task = ActiveTask(chain.army_runtime, world.tick);
    const auto matches_dispatch = [](const command::NodeRuntime &sender, const command::CommandTask &order) {
        const auto planned = std::ranges::find(sender.sent_tasks, order.recipient, &command::CommandTask::recipient);
        return planned != sender.sent_tasks.end() && planned->id == order.id;
    };
    if (!chain.assignment || !chain.group_task || !chain.army_task ||
        chain.assignment->parent_task != chain.group_task->id || chain.group_task->parent_task != chain.army_task->id ||
        chain.assignment->issuer != chain.group->id || chain.group_task->issuer != chain.army->id ||
        chain.assignment->author != chain.group->commander || chain.group_task->author != chain.army->commander ||
        !matches_dispatch(*chain.group_runtime, *chain.assignment) ||
        !matches_dispatch(*chain.army_runtime, *chain.group_task) ||
        ExternalOrder(world, *chain.regiment, chain.leaf_runtime->last_order_id))
        return {};
    for (const auto *task : {chain.assignment, chain.group_task, chain.army_task})
        if (task->priority >= PlayerOrderPriority || task->staff_directive != command::StaffDirective::None ||
            task->supersede_player_orders_through)
            return {};
    return chain;
}
} // namespace campaign::field
