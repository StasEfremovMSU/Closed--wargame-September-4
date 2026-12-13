// Included by RegimentCampaign.cpp after the legacy CSV schema is declared.
namespace field = campaign::field;

Mission TaskMission(command::TaskKind kind) {
    using enum command::TaskKind;
    switch (kind) {
    case Attack: case Flank: case Exploit: case MoveToArea:
        return Mission::Attack;
    case Support:
        return Mission::Support;
    case Withdraw: case Rally:
        return Mission::Withdraw;
    case Reserve:
        return Mission::Reserve;
    default:
        return Mission::Defend;
    }
}

namespace shadow = battle::regiment_shadow;
static_assert(ActionNames == shadow::ActionNames);

command::BrainContext FieldContext(const World &world, const field::Chain &chain,
                                   const command::LocalSituation &situation) {
    command::BrainContext context;
    context.tick = world.tick;
    context.node = chain.leaf;
    context.profile = command::FindProfile(CampaignCommandState(world).hierarchy, chain.leaf->commander);
    context.situation = &situation;
    context.memory = &chain.leaf_runtime->memory;
    context.orders = chain.leaf_runtime->orders;
    return context;
}

std::vector<RegimentId> FieldGroupChildren(const World &world, const field::Chain &chain) {
    std::vector<RegimentId> children;
    for (const auto id : chain.group->children)
        if (const auto *child = command::FindNode(CampaignCommandState(world).hierarchy, id);
            child && child->regiment)
            children.push_back(child->regiment);
    return children;
}

std::vector<shadow::Candidate> FieldCandidates(const World &world, const field::Chain &chain,
                                              const command::LocalSituation &situation,
                                              const NavigationService &navigation) {
    const auto context = FieldContext(world, chain, situation);
    const auto children = FieldGroupChildren(world, chain);
    const command::DecisionProposal baseline{
        .source_task = chain.assignment->id,
        .execution_order = chain.regiment->order,
        .next_memory = chain.leaf_runtime->memory,
    };
    const std::array ancestors{chain.group_task, chain.army_task};
    return shadow::Candidates({context, baseline, children, false,
        [&](const command::KnownContact &enemy) {
            return FindAttackRoute(navigation, world, *chain.regiment, enemy.estimated_pose,
                                   enemy.regiment).status == Status::Ok;
        },
        [&](Pose waypoint, RegimentId enemy) {
            return FindFlankRoute(navigation, world, *chain.regiment, waypoint, enemy).status == Status::Ok;
        },
        [&](Vec3 goal) {
            return FindSupportRoute(navigation, world, *chain.regiment, goal).status == Status::Ok;
        }, ancestors, Footprint(*chain.regiment).width_m, chain.regiment->melee_engaged});
}

void StepField(World &world, const NavigationService &navigation) {
    const auto result = Step(world, {}, {}, navigation);
    if (!result)
        throw std::runtime_error("BattleCore rejected a field step.");
    field::Resolve(world);
}

RegimentId FieldPartner(const World &world, const field::Chain &chain) {
    for (const auto child : chain.group->children)
        if (child != chain.leaf->id)
            if (const auto *node = command::FindNode(CampaignCommandState(world).hierarchy, child))
                return node->regiment;
    return {};
}

FeatureVector FieldFeatures(const World &world, const field::Chain &chain,
                            const command::LocalSituation &situation, const shadow::Candidate &choice) {
    const auto context = FieldContext(world, chain, situation);
    if (!context.profile)
        throw std::runtime_error("BattleCore omitted a field officer profile.");
    const auto children = FieldGroupChildren(world, chain);
    return shadow::Features(context, *chain.assignment, children, shadow::Action::Fsm, choice);
}

command::LocalSituation FieldObserve(const World &world, command::NodeId actor) {
    auto observation = command::BuildSituation(world, CampaignCommandState(world).hierarchy, actor, world.tick);
    if (!observation.value)
        throw std::runtime_error("BattleCore rejected a field observation.");
    return std::move(*observation.value);
}

OrderId DispatchFieldChoice(World &world, const field::Chain &chain, const shadow::Candidate &candidate) {
    auto order = shadow::ExecutionOrder(*chain.assignment, candidate, *chain.leaf,
                                        chain.regiment->formation, world.tick);
    if (!order)
        return {};
    order->id = {world.next_order_id};
    if (SubmitOrder(world, *order) != Status::Ok)
        return {};
    Runtime(CampaignCommandState(world), chain.leaf->id).last_order_id = order->id;
    return order->id;
}

struct FieldTrial {
    Action action;
    FeatureVector features;
    campaign::Metrics metrics;
    Headcounts survivors;
    bool win{}, applied{};
    nlohmann::json diagnostics;
};

bool FieldTaskSucceeded(const World &world, RegimentId regiment, RegimentId supported,
                        const command::CommandTask &assignment) {
    const auto *own = FindRegiment(world, regiment);
    if (!own || own->units.empty() || own->panic)
        return false;
    const auto goal = assignment.intent.objective_position;
    const auto radius = std::max(1.f, assignment.intent.objective_radius_m);
    const bool present = Distance(own->pose.position, goal) <= radius;
    switch (TaskMission(assignment.action)) {
    case Mission::Attack:
    case Mission::Defend:
        return present && std::ranges::none_of(world.regiments, [&](const auto &other) {
            return own->team != other.team && !other.units.empty() && !other.panic &&
                Distance(other.pose.position, goal) <= radius;
        });
    case Mission::Support: {
        const auto *ally = FindRegiment(world, supported);
        return ally && ally->team == own->team && !ally->units.empty() && !ally->panic &&
            (present || !assignment.intent.target_command) &&
            Distance(own->pose.position, ally->pose.position) <= 18.f;
    }
    case Mission::Withdraw:
        return present && !own->melee_engaged;
    case Mission::Reserve:
        return present && own->units.size() >= (own->initial_count + 1) / 2 &&
            bool(Commander(world, own->id)) && !own->melee_engaged;
    }
    return false;
}

FieldTrial EvaluateFieldChoice(const World &start, const field::Chain &chain,
                               const command::LocalSituation &situation, const shadow::Candidate &candidate,
                               const NavigationService &navigation, const CampaignLimits &limits,
                               const Policy *continuation, std::optional<RegimentId> supported) {
    const unsigned team = unsigned(chain.leaf->team);
    const auto actor = chain.leaf->id;
    const auto regiment = chain.leaf->regiment;
    const auto partner = FieldPartner(start, chain);
    const auto *known_enemy = NearestEnemy(situation);
    const auto enemy = known_enemy ? known_enemy->regiment : RegimentId{};
    const auto mission = TaskMission(chain.assignment->action);
    campaign::Tracker tracker(start, regiment, partner, enemy, mission, chain.assignment->intent.objective_position,
                              limits.horizon, {},
                              campaign::FieldMetrics{chain.assignment->intent.objective_radius_m, supported});
    World world = start;
    OrderId alternative;
    if (candidate.action != shadow::Action::Fsm)
        alternative = DispatchFieldChoice(world, chain, candidate);
    bool applied = candidate.action == shadow::Action::Fsm;
    auto group_task = chain.group_task->id;
    auto army_task = chain.army_task->id;
    unsigned switches{}, group_changes{}, army_changes{};
    const auto start_position = chain.regiment->pose.position;
    float distance_moved{};
    while (world.tick - start.tick < limits.horizon && world.outcome == BattleOutcome::Running) {
        const auto elapsed = world.tick - start.tick;
        if (continuation && !continuation->IsFsm() && elapsed && elapsed % DecisionInterval == 0 &&
            switches < limits.max_switches) {
            if (const auto current = field::ReadChain(world, actor); current &&
                (current->assignment->action != command::TaskKind::Support || field::SupportTarget(world, *current))) {
                const auto local = FieldObserve(world, actor);
                const auto options = FieldCandidates(world, *current, local, navigation);
                const auto best = std::ranges::max_element(options, {}, [&](const auto &option) {
                    return continuation->Score(FieldFeatures(world, *current, local, option));
                });
                if (best != options.end() && DispatchFieldChoice(world, *current, *best)) {
                    tracker.Observe(world, true);
                    ++switches;
                }
            }
        }
        StepField(world, navigation);
        const auto &state = CampaignCommandState(world);
        const auto *formation = FindRegiment(world, regiment);
        applied |= alternative && formation && formation->order && formation->order->id == alternative &&
            (formation->order->status == OrderStatus::Active || formation->order->status == OrderStatus::Completed);
        const auto new_group = Runtime(state, chain.group->id).memory.active_task;
        const auto new_army = Runtime(state, chain.army->id).memory.active_task;
        group_changes += new_group != group_task;
        army_changes += new_army != army_task;
        group_task = new_group;
        army_task = new_army;
        if ((world.tick - start.tick) % TicksPerSecond == 0 || world.outcome != BattleOutcome::Running) {
            tracker.Observe(world);
            if (const auto *own = FindRegiment(world, regiment))
                distance_moved = std::max(distance_moved, Distance(start_position, own->pose.position));
        }
    }
    const bool win = world.outcome == BattleOutcome::Victory && world.winner_team == int32_t(team);
    return {Action(candidate.action), FieldFeatures(start, chain, situation, candidate), tracker.Finish(world),
            Living(world), win, applied,
            {{"target", candidate.target.value},
             {"task_success", FieldTaskSucceeded(world, regiment, supported.value_or(RegimentId{}), *chain.assignment)},
             {"applied", applied}, {"end_tick", world.tick}, {"max_displacement_m", distance_moved},
             {"army_task_changes", army_changes}, {"group_task_changes", group_changes}, {"switches", switches},
             {"group_reports_received", Runtime(CampaignCommandState(world), chain.group->id).reports.size()},
             {"army_reports_received", Runtime(CampaignCommandState(world), chain.army->id).reports.size()}}};
}

struct FieldCollectionSummary {
    uint64_t complete_forks{}, incomplete_forks{}, unsupported_support_forks{},
        no_alternative_forks{}, inactive_chains{};
};

bool WriteFieldDecision(std::ostream &out, std::ostream &manifest, const World &start,
                        const field::Chain &chain, uint64_t fork, uint64_t scenario_seed, Split split,
                        command::TaskKind opposing_mission, std::string_view scenario,
                        const NavigationService &navigation, const CampaignLimits &limits,
                        const Policy *continuation, std::string_view continuation_id,
                        FieldCollectionSummary &summary) {
    std::optional<RegimentId> supported;
    if (chain.assignment->action == command::TaskKind::Support) {
        const auto target = field::SupportTarget(start, chain);
        if (!target) {
            ++summary.unsupported_support_forks;
            return false;
        }
        supported = target;
    }
    const auto situation = FieldObserve(start, chain.leaf->id);
    const auto options = FieldCandidates(start, chain, situation, navigation);
    if (options.size() < 2) {
        ++summary.no_alternative_forks;
        return false;
    }
    const auto trials = field::EvaluateCompleteFork<FieldTrial>(options, [&](const auto &choice) {
        return EvaluateFieldChoice(start, chain, situation, choice, navigation, limits, continuation, supported);
    });
    if (!trials) {
        ++summary.incomplete_forks;
        return false;
    }
    const auto split_name = SplitNames[unsigned(split)];
    const auto mission = TaskMission(chain.assignment->action);
    const auto mission_name = MissionNames[unsigned(mission)];
    const auto initial = Living(start);
    const unsigned team = unsigned(chain.leaf->team);
    auto branches = nlohmann::json::object();
    for (const auto &trial : *trials) {
        const auto action = ActionNames[unsigned(trial.action)];
        branches[action] = trial.diagnostics;
        const auto &m = trial.metrics;
        out << split_name << ',' << fork << ',' << action << ',' << (trial.action == Action::Fsm)
            << ',' << LossTrade(initial, trial.survivors, team)
            << ',' << trial.survivors[team] << ',' << trial.survivors[1 - team] << ',' << trial.win
            << ',' << mission_name << ',' << m.mission_score << ',' << m.combat << ',' << m.preserve
            << ',' << m.rout << ',' << m.support << ',' << m.speed << ',' << m.penalty << ',' << m.brigade << ',' << m.army;
        for (const auto value : trial.features)
            out << ',' << value;
        out << '\n';
    }
    manifest << nlohmann::json{
        {"schema_version", 1}, {"source", "generated_field"}, {"episode", fork}, {"split", split_name},
        {"scenario", scenario}, {"eligible", true}, {"panic", false}, {"player_controlled", false},
        {"start_id", "field-v1/" + std::to_string(scenario_seed)}, {"scenario_seed", scenario_seed},
        {"role", "regiment"}, {"intervention", "regiment_execution_order"},
        {"decision_tick", start.tick}, {"continuation", continuation_id},
        {"horizon_ticks", limits.horizon}, {"max_switches", limits.max_switches},
        {"actor_node", chain.leaf->id.value}, {"side", team},
        {"army_mission", MissionNames[unsigned(TaskMission(chain.army_task->action))]},
        {"opponent_mission", MissionNames[unsigned(TaskMission(opposing_mission))]}, {"assignment", mission_name},
        {"army_node", chain.army->id.value}, {"group_node", chain.group->id.value},
        {"army_task", chain.army_task->id.value}, {"group_task", chain.group_task->id.value},
        {"regiment_task", chain.assignment->id.value}, {"parent_reports_received", chain.group_runtime->reports.size()},
        {"army_reports_received", chain.army_runtime->reports.size()},
        {"support_target", supported.value_or(RegimentId{}).value}, {"branches", branches}
    }.dump() << '\n';
    return true;
}

struct GeneratedField {
    uint64_t seed;
    size_t defender;
    command::TaskKind defense;
    std::string_view name;
    World world;
};

GeneratedField MakeGeneratedField(uint64_t seed, uint64_t episode) {
    const auto scenario_seed = MixSeed(MixSeed(seed) + episode + 0x9e3779b97f4a7c15ULL);
    const auto sample = [&](uint64_t salt) {
        return float(MixSeed(scenario_seed + salt) >> 40) / 16777216.f;
    };
    using enum command::TaskKind;
    constexpr std::array defending_missions{Defend, Defend, Withdraw, Defend, Reserve};
    const auto defense = defending_missions[scenario_seed % defending_missions.size()];
    const auto defender = size_t(scenario_seed >> 63);
    const auto scenario = field::MakeScenario((2.f * sample(1) - 1.f) * Pi, 46.f + 14.f * sample(2),
                                               16.f + 6.f * sample(3), defender, defense);
    const auto name = defense == Withdraw ? "cover-withdrawal" :
                      defense == Reserve ? "uncommitted-reserve" : "assault-defended-post";
    auto created = CreateWorld(scenario, scenario_seed);
    if (!created) {
        const auto details = created.diagnostics.empty() ? "" : " " + created.diagnostics.front().message;
        throw std::runtime_error("BattleCore rejected a field scenario." + details);
    }
    return {scenario_seed, defender, defense, name, std::move(created.value)};
}

FieldCollectionSummary RunField(std::ostream &out, std::ostream &manifest, uint64_t episodes, uint64_t seed,
                                const NavigationService &navigation, const CampaignLimits &limits,
                                const Policy *continuation, std::string_view continuation_id) {
    FieldCollectionSummary summary;
    for (uint64_t episode = 0; episode < episodes; ++episode) {
        const auto split = EpisodeSplit(episode);
        auto generated = MakeGeneratedField(seed, episode);
        auto &world = generated.world;
        for (const auto seconds : field::DecisionSeconds) {
            const auto tick = seconds * TicksPerSecond;
            while (world.tick < tick && world.outcome == BattleOutcome::Running)
                StepField(world, navigation);
            if (world.outcome != BattleOutcome::Running)
                break;
            for (size_t side = 0; side < Teams; ++side)
                for (size_t i = 0; i < field::RegimentsPerArmy; ++i) {
                    const auto regiment = field::Regiment(side, (i + seconds / 15) % field::RegimentsPerArmy);
                    const auto chain = field::ReadChain(world, {regiment.value});
                    if (!chain) {
                        ++summary.inactive_chains;
                        continue;
                    }
                    if (WriteFieldDecision(out, manifest, world, *chain, summary.complete_forks, generated.seed, split,
                            side == generated.defender ? command::TaskKind::Attack : generated.defense,
                            generated.name, navigation, limits,
                            continuation, continuation_id, summary)) {
                        ++summary.complete_forks;
                        break;
                    }
                }
        }
    }
    return summary;
}
