// Included by RegimentCampaign.cpp after the generated field helpers.
struct FieldDuelAssignment {
    RegimentId regiment;
    RegimentId supported;
    command::CommandTask task;
};

struct FieldDuelDecision {
    struct ObservedOrder {
        OrderType type;
        Vec3 point;
    };

    Tick tick;
    RegimentId regiment;
    shadow::Candidate candidate;
    OrderId order;
    bool applied{};
    std::optional<ObservedOrder> observed;
};

struct FieldDuelSide {
    unsigned opportunities{}, submitted{}, applied{};
    std::vector<FieldDuelDecision> decisions;
};

using FieldDuelAssignments = std::array<std::vector<FieldDuelAssignment>, Teams>;

struct FieldDuelObservation {
    Headcounts alive;
    std::optional<Tick> last_loss_tick;
    std::array<Tick, Teams> exclusive_seconds{}, regiment_seconds{};
    Tick samples{}, contested_seconds{}, unoccupied_seconds{};

    void ObserveLosses(const World &world) {
        const auto current = Living(world);
        for (size_t team = 0; team < Teams; ++team)
            if (current[team] < alive[team])
                last_loss_tick = world.tick;
        alive = current;
    }

    void ObserveObjective(const World &world, const ScenarioObjective &objective) {
        Headcounts present{};
        for (const auto &regiment : world.regiments)
            if (!regiment.panic && !regiment.units.empty() &&
                Distance(regiment.pose.position, objective.center) <= objective.radius_m)
                ++present.at(regiment.team);
        ++samples;
        for (size_t team = 0; team < Teams; ++team) {
            regiment_seconds[team] += present[team];
            exclusive_seconds[team] += present[team] && !present[1 - team];
        }
        contested_seconds += present[0] && present[1];
        unoccupied_seconds += !present[0] && !present[1];
    }
};

FieldDuelAssignments OpeningAssignments(const World &opening) {
    FieldDuelAssignments assignments;
    for (const auto &regiment : opening.regiments) {
        const auto chain = field::ReadChain(opening, {regiment.id.value});
        if (!chain)
            continue;
        const auto supported = field::SupportTarget(opening, *chain);
        if (chain->assignment->action != command::TaskKind::Support || supported)
            assignments.at(regiment.team).push_back({regiment.id, supported, *chain->assignment});
    }
    return assignments;
}

void ChooseFieldDuelOrders(World &world, const NavigationService &navigation, const CampaignLimits &limits,
                           const std::array<const Policy *, Teams> &policies,
                           std::array<FieldDuelSide, Teams> &sides) {
    struct Selection {
        field::Chain chain;
        shadow::Candidate candidate;
    };
    std::vector<Selection> selections;
    // Both sides rank choices against the same state before any new execution orders are queued.
    for (const auto &regiment : world.regiments) {
        const auto team = size_t(regiment.team);
        const auto chain = field::ReadChain(world, {regiment.id.value});
        if (!chain || (chain->assignment->action == command::TaskKind::Support &&
                      !field::SupportTarget(world, *chain)))
            continue;
        const auto situation = FieldObserve(world, chain->leaf->id);
        const auto options = FieldCandidates(world, *chain, situation, navigation);
        if (options.size() < 2)
            continue;
        ++sides[team].opportunities;
        const auto &policy = *policies[team];
        if (policy.IsFsm() || sides[team].submitted >= limits.max_switches)
            continue;
        auto best = options.begin();
        auto best_score = policy.Score(FieldFeatures(world, *chain, situation, *best));
        for (auto option = std::next(best); option != options.end(); ++option) {
            const auto score = policy.Score(FieldFeatures(world, *chain, situation, *option));
            if (score > best_score) {
                best = option;
                best_score = score;
            }
        }
        if (best->action != shadow::Action::Fsm)
            selections.push_back({*chain, *best});
    }
    for (const auto &selection : selections) {
        auto &side = sides.at(selection.chain.leaf->team);
        if (side.submitted >= limits.max_switches)
            continue;
        const auto order = DispatchFieldChoice(world, selection.chain, selection.candidate);
        side.submitted += bool(order);
        side.decisions.push_back({world.tick, selection.chain.regiment->id, selection.candidate, order});
    }
}

void ObserveFieldDuelOrders(const World &world, FieldDuelSide &side) {
    // A translated regiment order is due on the tick on which it is submitted.
    for (auto decision = side.decisions.rbegin(); decision != side.decisions.rend() &&
         decision->tick + 1 == world.tick; ++decision) {
        if (!decision->order)
            continue;
        const auto *formation = FindRegiment(world, decision->regiment);
        if (!formation || !formation->order || formation->order->id != decision->order)
            continue;
        const auto &order = *formation->order;
        decision->observed = FieldDuelDecision::ObservedOrder{order.type, order.point};
        decision->applied = order.status == OrderStatus::Active || order.status == OrderStatus::Completed;
        side.applied += decision->applied;
    }
}

nlohmann::json FieldDuelSideResult(const World &world, size_t team, const Policy &policy,
                                   const FieldDuelSide &side, const std::vector<FieldDuelAssignment> &assignments,
                                   unsigned initial, unsigned alive) {
    unsigned live_parents{}, parent_reports{};
    const auto &state = CampaignCommandState(world);
    for (const auto &node : state.hierarchy.nodes) {
        if (node.team != int32_t(team) || node.level == command::Level::Regiment)
            continue;
        live_parents += field::LiveCommander(world, node);
        if (const auto *runtime = field::Runtime(state, node.id))
            parent_reports += unsigned(runtime->reports.size());
    }
    const auto tasks_succeeded = std::ranges::count_if(assignments, [&](const auto &assignment) {
        return FieldTaskSucceeded(world, assignment.regiment, assignment.supported, assignment.task);
    });
    auto decisions = nlohmann::json::array();
    unsigned destination_mismatches{};
    for (const auto &decision : side.decisions) {
        nlohmann::json destination = nullptr, observed_point = nullptr, observed_type = nullptr, mismatch = nullptr;
        if (const auto &point = decision.candidate.destination)
            destination = {point->x, point->y};
        if (const auto &observed = decision.observed) {
            observed_point = {observed->point.x, observed->point.y, observed->point.z};
            observed_type = OrderNames[unsigned(observed->type)];
            if (const auto &point = decision.candidate.destination) {
                const bool changed = *point != observed->point;
                mismatch = changed;
                destination_mismatches += changed;
            }
        }
        decisions.push_back({
            {"tick", decision.tick}, {"regiment", decision.regiment.value},
            {"action", ActionNames[unsigned(decision.candidate.action)]},
            {"target", decision.candidate.target.value},
            {"destination", std::move(destination)},
            {"order", decision.order.value}, {"applied_next_tick", decision.applied},
            {"observed_point", std::move(observed_point)}, {"observed_order_type", std::move(observed_type)},
            {"destination_mismatch", std::move(mismatch)},
        });
    }
    return {
        {"policy", policy.Identity()}, {"alive", alive}, {"losses", initial - alive},
        {"opening_tasks", assignments.size()}, {"opening_tasks_succeeded", tasks_succeeded},
        {"live_parent_commanders", live_parents}, {"parent_reports", parent_reports},
        {"opportunities", side.opportunities}, {"selected_alternatives", side.decisions.size()},
        {"submitted", side.submitted}, {"applied", side.applied}, {"destination_mismatches", destination_mismatches},
        {"decisions", std::move(decisions)},
    };
}

void RunFieldDuels(std::ostream &out, uint64_t episodes, uint64_t seed, const NavigationService &navigation,
                    const CampaignLimits &limits, const std::array<Policy, Teams> &policies) {
    for (uint64_t episode = 0; episode < episodes; ++episode) {
        auto generated = MakeGeneratedField(seed, episode);
        auto &opening = generated.world;
        const auto start_tick = opening.tick;
        const auto start_hash = std::to_string(StateHash(opening));
        const auto start_alive = Living(opening);
        if (!opening.scenario.objective)
            throw std::runtime_error("Generated field duel scenario has no objective.");
        const auto &objective = *opening.scenario.objective;
        FieldDuelObservation prefix{.alive = start_alive};
        std::array<std::string_view, Teams> missions;
        for (size_t team = 0; team < Teams; ++team)
            missions[team] = MissionNames[unsigned(team == generated.defender ? TaskMission(generated.defense) :
                                                   Mission::Attack)];
        while (opening.tick - start_tick < std::min(limits.horizon, DecisionInterval) &&
               opening.outcome == BattleOutcome::Running) {
            StepField(opening, navigation);
            if ((opening.tick - start_tick) % TicksPerSecond == 0)
                prefix.ObserveLosses(opening);
        }
        prefix.ObserveLosses(opening);
        const auto assignments = OpeningAssignments(opening);
        const auto decision_start_hash = std::to_string(StateHash(opening));

        for (size_t orientation = 0; orientation < Teams; ++orientation) {
            const std::array side_policies{&policies[orientation], &policies[1 - orientation]};
            std::array<FieldDuelSide, Teams> sides;
            World world = opening;
            auto observation = prefix;
            while (world.tick - start_tick < limits.horizon && world.outcome == BattleOutcome::Running) {
                if ((world.tick - start_tick) % DecisionInterval == 0)
                    ChooseFieldDuelOrders(world, navigation, limits, side_policies, sides);
                StepField(world, navigation);
                for (auto &side : sides)
                    ObserveFieldDuelOrders(world, side);
                if ((world.tick - start_tick) % TicksPerSecond == 0) {
                    observation.ObserveLosses(world);
                    observation.ObserveObjective(world, objective);
                }
            }
            observation.ObserveLosses(world);
            auto results = nlohmann::json::array();
            for (size_t team = 0; team < Teams; ++team)
                results.push_back(FieldDuelSideResult(world, team, *side_policies[team], sides[team],
                                                      assignments[team], start_alive[team], observation.alive[team]));
            const bool victory = world.outcome == BattleOutcome::Victory;
            const auto outcome = victory ? "victory" : world.outcome == BattleOutcome::Draw ? "draw" : "timeout";
            out << nlohmann::json{
                {"schema_version", 1}, {"episode", episode}, {"orientation", orientation},
                {"seed", seed}, {"scenario_seed", generated.seed}, {"scenario", generated.name},
                {"defender", generated.defender}, {"missions", missions},
                {"start_tick", start_tick}, {"start_hash", start_hash}, {"start_alive", start_alive},
                {"decision_start_tick", opening.tick}, {"decision_start_hash", decision_start_hash},
                {"end_hash", std::to_string(StateHash(world))}, {"horizon_ticks", limits.horizon},
                {"elapsed_ticks", world.tick - start_tick}, {"max_switches", limits.max_switches},
                {"outcome", outcome}, {"winner", victory ? world.winner_team : -1}, {"sides", std::move(results)},
                {"last_loss_observed_tick", observation.last_loss_tick
                    ? nlohmann::json(*observation.last_loss_tick) : nlohmann::json(nullptr)},
                {"objective_control", {
                    {"radius_m", objective.radius_m}, {"samples", observation.samples},
                    {"exclusive_seconds", observation.exclusive_seconds}, {"regiment_seconds", observation.regiment_seconds},
                    {"contested_seconds", observation.contested_seconds},
                    {"unoccupied_seconds", observation.unoccupied_seconds},
                }},
            }.dump() << '\n';
        }
        out.flush();
    }
}
