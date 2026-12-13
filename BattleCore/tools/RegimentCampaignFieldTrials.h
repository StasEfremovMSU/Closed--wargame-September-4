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

bool WithinPursuit(const command::CommandTask &task, Vec3 point) {
    return !task.authority.pursuit_limit_m ||
        Distance(task.intent.objective_position, point) <= *task.authority.pursuit_limit_m;
}

std::vector<Candidate> FieldCandidates(const World &world, const field::Chain &chain,
                                      const command::LocalSituation &situation,
                                      const NavigationService &navigation) {
    using enum command::TaskKind;
    std::vector<Candidate> choices{{Action::Fsm, {}}};
    const auto &order = *chain.assignment;
    const auto &own = situation.own;
    const std::array tasks{chain.assignment, chain.group_task, chain.army_task};
    if (std::ranges::any_of(tasks, [&](const auto *task) {
        const auto &authority = task->authority;
        return (authority.initiative != command::InitiativePolicy::WithinIntent &&
                authority.initiative != command::InitiativePolicy::Free) ||
               (authority.acceptable_loss_fraction &&
                (!own.initial || 1.f - float(own.living) / float(own.initial) > *authority.acceptable_loss_fraction));
    }))
        return choices;
    auto alternative = order;
    alternative.received_tick.reset();
    alternative.not_before_tick.reset();
    alternative.created_tick = world.tick;
    if (alternative.duration_ticks) {
        const auto origin = order.duration_origin == command::DurationOrigin::Created
            ? order.created_tick : *order.received_tick;
        const auto remaining = *order.duration_ticks - (world.tick - origin);
        const auto duration_end = world.tick + std::min(remaining, std::numeric_limits<Tick>::max() - world.tick);
        alternative.expiry_tick = std::min(alternative.expiry_tick.value_or(duration_end), duration_end);
        alternative.duration_ticks.reset();
    }
    if (order.action == Defend || order.action == Reserve || order.action == HoldArea ||
        order.action == Withdraw || (order.action == Support && order.intent.target_command)) {
        // A new station retains the mission and fits inside the assigned area.
        const float direction = order.action == Withdraw ? -.55f : .55f;
        const auto station = order.intent.objective_position + Forward(own.pose.yaw) *
            (order.intent.objective_radius_m * direction);
        const auto support = std::ranges::find(situation.contacts, order.intent.target_regiment,
                                               &command::KnownContact::regiment);
        const bool supports_ally = order.action != Support || (support != situation.contacts.end() &&
            support->allegiance == command::Allegiance::Friendly &&
            Distance(station, support->estimated_pose.position) <= 18.f);
        if (order.intent.objective_radius_m >= 5.f && Distance(station, own.pose.position) > 2.f &&
            supports_ally && std::ranges::all_of(tasks, [&](const auto *task) { return WithinPursuit(*task, station); }) &&
            FindSupportRoute(navigation, world, *chain.regiment, station).status == Status::Ok) {
            alternative.intent.objective_position = station;
            alternative.intent.objective_radius_m = 2.f;
            choices.push_back({order.action == Withdraw ? Action::Withdraw : Action::Hold, alternative});
        }
        return choices;
    }
    if (order.action != Attack && order.action != Flank && order.action != Exploit)
        return choices;

    const auto pursuit_bounds = [&](Vec3 point) {
        return std::ranges::all_of(tasks, [&](const auto *task) { return WithinPursuit(*task, point); });
    };
    const auto allowed_target = [&](RegimentId enemy) {
        return std::ranges::all_of(tasks, [&](const auto *task) {
            return task->intent.target_regiment == enemy || task->authority.may_change_target;
        });
    };
    const command::KnownContact *target = nullptr;
    const command::KnownContact *other = nullptr;
    for (const auto &contact : situation.contacts) {
        if (contact.allegiance != command::Allegiance::Enemy ||
            contact.source != command::ObservationSource::Direct || contact.confidence <= 0.f ||
            contact.estimated_strength.value_or(0) <= 0 || !pursuit_bounds(contact.estimated_pose.position) ||
            !allowed_target(contact.regiment))
            continue;
        if (contact.regiment == order.intent.target_regiment)
            target = &contact;
        else if (!other)
            other = &contact;
    }
    if (!target)
        target = other;
    if (!target)
        return choices;
    if (order.action == Attack && other &&
        FindAttackRoute(navigation, world, *chain.regiment, other->estimated_pose, other->regiment).status == Status::Ok) {
        auto attack = alternative;
        attack.intent.target_regiment = other->regiment;
        choices.push_back({Action::Attack, attack});
    }
    if (order.action != Flank && std::ranges::all_of(tasks, [](const auto *task) {
        return task->authority.may_pursue && task->authority.may_break_formation && !task->intent.flank_waypoint;
    })) {
        const auto observed = target->estimated_pose;
        const auto displacement = Right(observed.yaw) * (12.f + .5f * Footprint(*chain.regiment).width_m);
        for (const float side : {-1.f, 1.f}) {
            const auto position = observed.position + displacement * side - Forward(observed.yaw) * 5.f;
            const auto toward = observed.position - position;
            const Pose waypoint{position, std::atan2(toward.y, toward.x)};
            if (!pursuit_bounds(position) ||
                FindFlankRoute(navigation, world, *chain.regiment, waypoint, target->regiment).status != Status::Ok)
                continue;
            auto flank = alternative;
            flank.action = Flank;
            flank.intent.target_regiment = target->regiment;
            flank.intent.flank_waypoint = waypoint;
            choices.push_back({Action::Flank, flank});
            break;
        }
    }
    return choices;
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
                            const command::LocalSituation &situation, const Candidate &choice) {
    namespace shadow = battle::regiment_shadow;
    static_assert(ActionNames == shadow::ActionNames);
    shadow::Candidate candidate{shadow::Action(choice.action), {}, {}};
    if (choice.task) {
        const auto &intent = choice.task->intent;
        candidate.target = intent.target_regiment;
        candidate.destination = intent.flank_waypoint ? intent.flank_waypoint->position : intent.objective_position;
        if (choice.action == Action::Attack) {
            const auto target = std::ranges::find(situation.contacts, candidate.target, &command::KnownContact::regiment);
            if (target != situation.contacts.end())
                candidate.destination = target->estimated_pose.position;
        }
    }
    command::BrainContext context;
    context.tick = world.tick;
    context.node = chain.leaf;
    context.profile = command::FindProfile(CampaignCommandState(world).hierarchy, chain.leaf->commander);
    if (!context.profile)
        throw std::runtime_error("BattleCore omitted a field officer profile.");
    context.situation = &situation;
    context.memory = &chain.leaf_runtime->memory;
    const std::array brigade{FieldPartner(world, chain)};
    return shadow::Features(context, *chain.assignment, brigade, shadow::Action::Fsm, candidate);
}

command::LocalSituation FieldObserve(const World &world, command::NodeId actor) {
    auto observation = command::BuildSituation(world, CampaignCommandState(world).hierarchy, actor, world.tick);
    if (!observation.value)
        throw std::runtime_error("BattleCore rejected a field observation.");
    return std::move(*observation.value);
}

OrderId DispatchFieldChoice(World &world, const field::Chain &chain, const command::LocalSituation &situation,
                            const Candidate &candidate) {
    auto alternative = *candidate.task;
    if (candidate.action == Action::Hold)
        alternative.action = command::TaskKind::MoveToArea;
    else if (candidate.action == Action::Attack) {
        const auto target = std::ranges::find(situation.contacts, alternative.intent.target_regiment,
                                             &command::KnownContact::regiment);
        if (target == situation.contacts.end())
            return {};
        alternative.intent.objective_position = target->estimated_pose.position;
    }
    if (alternative.intent.flank_waypoint)
        alternative.intent.objective_position = alternative.intent.flank_waypoint->position;
    const auto translated = command::TranslateRegimentTask(alternative, chain.regiment->id,
                                                           chain.regiment->formation, world.tick);
    if (!translated.value)
        return {};
    auto order = translated.value->order;
    order.issuer = chain.leaf->commander;
    if (alternative.intent.flank_waypoint)
        order.facing = alternative.intent.flank_waypoint->yaw;
    order.id = {world.next_order_id};
    if (SubmitOrder(world, order) != Status::Ok)
        return {};
    Runtime(CampaignCommandState(world), chain.leaf->id).last_order_id = order.id;
    return order.id;
}

struct FieldTrial {
    Action action;
    FeatureVector features;
    campaign::Metrics metrics;
    Headcounts survivors;
    bool win{}, applied{};
    nlohmann::json diagnostics;
};

bool FieldTaskSucceeded(const World &world, RegimentId regiment, RegimentId partner,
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
        const auto supported = assignment.intent.target_regiment ? assignment.intent.target_regiment : partner;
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
                               const command::LocalSituation &situation, const Candidate &candidate,
                               const NavigationService &navigation, const CampaignLimits &limits,
                               const Policy *continuation) {
    const unsigned team = unsigned(chain.leaf->team);
    const auto actor = chain.leaf->id;
    const auto regiment = chain.leaf->regiment;
    const auto partner = FieldPartner(start, chain);
    const auto *known_enemy = NearestEnemy(situation);
    const auto enemy = known_enemy ? known_enemy->regiment : RegimentId{};
    const auto mission = TaskMission(chain.assignment->action);
    campaign::Tracker tracker(start, regiment, partner, enemy, mission, chain.assignment->intent.objective_position,
                              limits.horizon, {}, campaign::FieldMetrics{chain.assignment->intent.objective_radius_m});
    World world = start;
    OrderId alternative;
    if (candidate.task)
        alternative = DispatchFieldChoice(world, chain, situation, candidate);
    bool applied = !candidate.task;
    auto group_task = chain.group_task->id;
    auto army_task = chain.army_task->id;
    unsigned switches{}, group_changes{}, army_changes{};
    const auto start_position = chain.regiment->pose.position;
    float distance_moved{};
    while (world.tick - start.tick < limits.horizon && world.outcome == BattleOutcome::Running) {
        const auto elapsed = world.tick - start.tick;
        if (continuation && !continuation->IsFsm() && elapsed && elapsed % DecisionInterval == 0 &&
            switches < limits.max_switches) {
            if (const auto current = field::ReadChain(world, actor)) {
                const auto local = FieldObserve(world, actor);
                const auto options = FieldCandidates(world, *current, local, navigation);
                const auto best = std::ranges::max_element(options, {}, [&](const auto &option) {
                    return continuation->Score(FieldFeatures(world, *current, local, option));
                });
                if (best->task && DispatchFieldChoice(world, *current, local, *best)) {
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
    return {candidate.action, FieldFeatures(start, chain, situation, candidate), tracker.Finish(world),
            Living(world), win, applied,
            {{"target", candidate.task ? candidate.task->intent.target_regiment.value : 0},
             {"task_success", FieldTaskSucceeded(world, regiment, partner, *chain.assignment)},
             {"applied", applied}, {"end_tick", world.tick}, {"max_displacement_m", distance_moved},
             {"army_task_changes", army_changes}, {"group_task_changes", group_changes}, {"switches", switches},
             {"group_reports_received", Runtime(CampaignCommandState(world), chain.group->id).reports.size()},
             {"army_reports_received", Runtime(CampaignCommandState(world), chain.army->id).reports.size()}}};
}

bool WriteFieldDecision(std::ostream &out, std::ostream &manifest, const World &start,
                        const field::Chain &chain, uint64_t fork, uint64_t scenario_seed, Split split,
                        command::TaskKind opposing_mission, std::string_view scenario,
                        const NavigationService &navigation, const CampaignLimits &limits,
                        const Policy *continuation, std::string_view continuation_id) {
    const auto situation = FieldObserve(start, chain.leaf->id);
    const auto options = FieldCandidates(start, chain, situation, navigation);
    if (options.size() < 2)
        return false;
    std::vector<FieldTrial> trials;
    for (const auto &choice : options) {
        auto trial = EvaluateFieldChoice(start, chain, situation, choice, navigation, limits, continuation);
        if (trial.applied)
            trials.push_back(std::move(trial));
    }
    if (trials.size() < 2)
        return false;
    const auto split_name = SplitNames[unsigned(split)];
    const auto mission = TaskMission(chain.assignment->action);
    const auto mission_name = MissionNames[unsigned(mission)];
    const auto initial = Living(start);
    const unsigned team = unsigned(chain.leaf->team);
    auto branches = nlohmann::json::object();
    for (const auto &trial : trials) {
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
        {"horizon_ticks", limits.horizon}, {"actor_node", chain.leaf->id.value}, {"side", team},
        {"army_mission", MissionNames[unsigned(TaskMission(chain.army_task->action))]},
        {"opponent_mission", MissionNames[unsigned(TaskMission(opposing_mission))]}, {"assignment", mission_name},
        {"army_node", chain.army->id.value}, {"group_node", chain.group->id.value},
        {"army_task", chain.army_task->id.value}, {"group_task", chain.group_task->id.value},
        {"regiment_task", chain.assignment->id.value}, {"parent_reports_received", chain.group_runtime->reports.size()},
        {"army_reports_received", chain.army_runtime->reports.size()}, {"branches", branches}
    }.dump() << '\n';
    return true;
}

void RunField(std::ostream &out, std::ostream &manifest, uint64_t episodes, uint64_t seed,
              const NavigationService &navigation, const CampaignLimits &limits,
              const Policy *continuation, std::string_view continuation_id) {
    uint64_t fork{};
    for (uint64_t episode = 0; episode < episodes; ++episode) {
        const auto scenario_seed = MixSeed(MixSeed(seed) + episode + 0x9e3779b97f4a7c15ULL);
        const auto split = EpisodeSplit(episode);
        const auto sample = [&](uint64_t salt) {
            return float(MixSeed(scenario_seed + salt) >> 40) / 16777216.f;
        };
        using enum command::TaskKind;
        constexpr std::array defending_missions{Defend, Defend, Withdraw, Defend, Reserve};
        const auto defense = defending_missions[scenario_seed % defending_missions.size()];
        const auto defender = size_t(scenario_seed >> 63);
        const auto scenario = field::MakeScenario((2.f * sample(1) - 1.f) * Pi, 46.f + 14.f * sample(2),
                                                   16.f + 6.f * sample(3), defender, defense);
        const auto scenario_name = defense == Withdraw ? "cover-withdrawal" :
                                   defense == Reserve ? "uncommitted-reserve" : "assault-defended-post";
        auto created = CreateWorld(scenario, scenario_seed);
        if (!created) {
            const auto details = created.diagnostics.empty() ? "" : " " + created.diagnostics.front().message;
            throw std::runtime_error("BattleCore rejected a field scenario." + details);
        }
        auto &world = created.value;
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
                    if (chain && WriteFieldDecision(out, manifest, world, *chain, fork, scenario_seed, split,
                            side == defender ? Attack : defense, scenario_name, navigation, limits,
                            continuation, continuation_id)) {
                        ++fork;
                        break;
                    }
                }
        }
    }
}
