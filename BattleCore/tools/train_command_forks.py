"""Validate command forks and, on explicit request, fit offline rankers."""

import argparse
from collections import Counter, defaultdict
from dataclasses import dataclass
import hashlib
import json
import math
from pathlib import Path
import statistics


LEVELS = ("army", "group", "regiment")
SPLITS = ("train", "validation", "test")
HOLD_AREA_TASKS = (0, 3, 4, 8, 11)  # HoldArea, Defend, Screen, Reserve, Reform in TaskKind.
PROFILE = ("tactical_skill", "initiative", "discipline", "aggression", "caution", "charisma",
           "leadership", "reaction_delay_ticks", "reevaluation_ticks", "minimum_commitment_ticks",
           "command_capacity", "command_radius_m")
REJECTIONS = frozenset(("duplicate", "inconsistent_family", "ineligible", "ineffective", "undelivered",
                        "no_follow_through", "unsupported_level", "indistinguishable_features"))


def selected_levels(requested):
    if requested is None:
        return LEVELS
    requested = tuple(requested)
    if not requested or any(level not in LEVELS for level in requested) or len(set(requested)) != len(requested):
        raise ValueError("levels must be unique members of: " + ", ".join(LEVELS))
    return requested


def finite(value):
    return type(value) in (float, int, bool) and math.isfinite(value)


def integer(value, minimum=0):
    return type(value) is int and value >= minimum


def require(condition, reason="invalid"):
    if not condition:
        raise ValueError(reason)


def category(value, upper):
    require(integer(value) and value <= upper)
    return value


def position(value):
    if isinstance(value, dict):
        value = [value.get(axis) for axis in ("x", "y", "z")]
    if isinstance(value, list) and len(value) == 3 and all(finite(axis) for axis in value):
        return value
    return None


def distance(origin, destination):
    destination = position(destination)
    return min(math.dist(origin, destination), 10000.0) if origin and destination else 0.0


def candidate_features(observation, candidate):
    """Use explicit, decision-time fields. Relative geometry and categorical counts omit identities."""
    situation = observation["situation"]
    own = situation["own"]
    origin = position(own.get("pose", {}).get("position"))
    context = {"bias": 1.0, "own.fraction_living": own["living"] / max(1, own["initial"])}
    for field in ("panic", "morale", "cohesion", "fatigue", "ammunition_fraction", "under_ranged_fire"):
        value = own.get(field)
        if finite(value):
            context[f"own.{field}"] = float(value)
    for field in PROFILE:
        value = observation["profile"].get(field)
        if finite(value):
            context[f"profile.{field}"] = float(value)
    children = observation["children"]
    context["own.child_count"] = len(children)
    for flag in ("panic", "melee_engaged", "field_battery"):
        context[f"children.{flag}"] = sum(child.get(flag) is True for child in children)
    for collection, fields in (("threats", ("strength", "confidence", "under_ranged_fire", "cavalry_approaching")),
                               ("contacts", ("estimated_strength", "confidence")),
                               ("terrain", ("cover", "passability", "height_advantage"))):
        items = situation[collection]
        context[f"{collection}.count"] = len(items)
        for field in fields:
            values = [item[field] for item in items if finite(item.get(field))]
            if values:
                context[f"{collection}.{field}"] = float(statistics.mean(values))
    for order in observation["active_orders"]:
        key = f"active_orders.{category(order['action'], 11)}"
        context[key] = context.get(key, 0) + 1

    kinds = Counter()
    features = defaultdict(float)
    for task in candidate["tasks"]:
        action = f"task.{category(task['action'], 11)}"
        kinds[action] += 1
        intent = task["intent"]
        features[f"{action}.distance"] += distance(origin, intent.get("objective_position"))
        radius = intent.get("objective_radius_m")
        if finite(radius):
            features[f"{action}.objective_radius_m"] += float(radius)
        for field in ("priority", "formation_columns", "formation_spacing_m", "duration_ticks"):
            value = task.get(field)
            if finite(value):
                features[f"{action}.{field}"] += float(value)
    order = candidate["order"]
    if order is not None:
        action = f"order.{category(order['type'], 10)}"
        kinds[action] += 1
        features[f"{action}.distance"] = distance(origin, order.get("point"))
        features[f"{action}.pace.{category(order.get('pace', 0), 2)}"] = 1.0
    if not kinds:
        kinds["no_proposal"] = 1
    # Context-only features cancel in a paired comparison. Interaction terms let the
    # same candidate rank differently as the observer's situation changes.
    for kind, count in kinds.items():
        for name, value in context.items():
            if value:
                features[f"{kind}*{name}"] = count * value
    return dict(features)


def metadata(row):
    require(row["schema_version"] == 1 and type(row["schema_version"]) is int)
    for field in ("battle_id", "split_id", "pair_id", "scenario"):
        require(isinstance(row[field], str) and bool(row[field].strip()))
    for field in ("seed", "fork_tick", "decision_tick", "horizon_tick", "node"):
        require(integer(row[field]))
    require(type(row["team"]) is int and row["node"] > 0)
    require(row["fork_tick"] <= row["decision_tick"] < row["horizon_tick"])
    return (row["split_id"], row["seed"], row["team"], row["node"], row["decision_tick"])


def observation_at_decision(row):
    observation = row["observation"]
    require(isinstance(observation["profile"], dict))
    situation = observation["situation"]
    require(situation["observer"] == row["node"] and situation["tick"] == row["decision_tick"])
    own = situation["own"]
    require(integer(own["initial"]) and integer(own["living"]) and own["living"] <= own["initial"])
    require(own["living"] > 0 and not own.get("panic", False), "ineligible")
    for records in (observation["children"], observation["active_orders"], situation["contacts"],
                    situation["threats"], situation["terrain"]):
        require(isinstance(records, list) and all(isinstance(item, dict) for item in records))
    for order in observation["active_orders"]:
        for time in (order.get("created_tick"), order.get("received_tick")):
            require(time is None or integer(time) and time <= row["decision_tick"])
        require(order.get("status", 2) == 2)
    for contact in situation["contacts"]:
        tick = contact.get("observed_tick", row["decision_tick"])
        require(integer(tick) and tick <= row["decision_tick"])
    return observation


def signature(record, fields):
    return tuple(json.dumps(record.get(field), sort_keys=True) for field in fields)


def active_order_event(event, last):
    order = event.get("order")
    if not isinstance(order, dict) or order.get("player_direct", False):
        return False
    activated = event.get("activated_tick")
    if activated is None and order.get("status") in (1, 2):
        activated = order.get("delivery_tick")
    return integer(activated) and activated <= last and integer(order.get("created_tick")) and order["created_tick"] <= activated


def execution_effect(event, goal, radius, assignment_action=None):
    if "objective_execution" in event:
        measured = event["objective_execution"]
        require(finite(measured) and 0 <= measured <= 1)
        return measured
    order = event["order"]
    point = position(goal)
    start = position(event.get("initial_pose", {}).get("position"))
    end = position(event.get("last_observed_pose", {}).get("position"))
    if point is None or start is None or end is None:
        return 0.0
    final_distance = math.dist(end, point)
    if assignment_action in HOLD_AREA_TASKS or order["type"] in (0, 5, 7):
        return float(final_distance <= radius and event["last_observed_tick"] > event["first_observed_tick"])
    if event.get("active_without_route", False):
        return 0.0
    return min(1.0, max(0.0, math.dist(start, point) - final_distance) / 20)


def branch_signals(branch, row):
    require(integer(branch["state_hash"]) and branch["state_hash"] < 2**64)
    candidate = branch["candidate"]
    tasks, order = candidate["tasks"], candidate["order"]
    require(isinstance(tasks, list) and (order is None or isinstance(order, dict)))
    require(all(isinstance(task, dict) for task in tasks))
    require(not order or not order.get("player_direct", False), "ineligible")
    for field in ("deliveries", "follow_through", "outcomes"):
        require(isinstance(branch[field], list) and all(isinstance(item, dict) for item in branch[field]))
    first, horizon = row["decision_tick"], row["horizon_tick"]
    last = branch.get("end_tick", horizon)
    require(integer(last) and first < last <= horizon)
    require(last == horizon or branch.get("battle_outcome") in (1, 2))
    deliveries = branch["deliveries"]
    task_fields = ("recipient", "action", "priority", "intent", "staff_directive")
    required = Counter(signature(task, task_fields) for task in tasks)
    delivered_roots = defaultdict(list)
    delivered = {}
    for event in deliveries:
        received = event.get("received_tick")
        task = event["task"]
        require(isinstance(task, dict) and integer(task["id"]) and isinstance(event["root"], bool))
        if received is not None:
            require(integer(received) and received <= last)
            if event.get("delivery_status") in (None, 2):
                require(integer(task["created_tick"]) and task["created_tick"] <= received)
                require(task["id"] not in delivered)
                delivered[task["id"]] = task
                if event["root"] and task["created_tick"] <= first:
                    delivered_roots[signature(task, task_fields)].append(task["id"])
    require(all(len(delivered_roots[key]) >= count for key, count in required.items()), "undelivered")
    # Follow the realized edges rooted in these proposals. Older tracked orders
    # can occur in the same rollout and do not establish execution of a new choice.
    linked = {task_id for key in required for task_id in delivered_roots[key]}
    while True:
        descendants = {task["id"] for task in delivered.values() if task.get("parent_task") in linked}
        if descendants <= linked:
            break
        linked.update(descendants)
    # The collector records direct Order activation as follow-through because it bypasses dispatch.
    effects = []
    direct_order_seen = False
    order_fields = ("type", "point", "recipient", "target_unit", "target_regiment", "pace", "move_columns")
    for event in branch["follow_through"]:
        start, end = event["first_observed_tick"], event["last_observed_tick"]
        require(integer(start) and integer(end) and first <= start <= end <= last)
        require(finite(event["displacement_m"]) and event["displacement_m"] >= 0)
        if not active_order_event(event, end):
            continue
        observed_order = event["order"]
        matches_order = (order is not None and observed_order["created_tick"] <= first and
                         signature(order, order_fields) == signature(observed_order, order_fields))
        direct_order_seen |= matches_order
        parent = delivered.get(event.get("parent_task")) if event.get("parent_task") in linked else None
        if matches_order or parent is not None:
            intent = parent["intent"] if parent else {}
            goal = intent.get("objective_position", observed_order.get("point"))
            radius = intent.get("objective_radius_m", 5.0)
            require(finite(radius) and radius >= 0)
            effects.append(execution_effect(event, goal, radius, parent["action"] if parent else None))
    if order is not None:
        require(direct_order_seen, "undelivered")
    task_effect = statistics.mean(effects) if effects else 0.0

    outcomes = {}
    for item in branch["outcomes"]:
        team, start, end = item["team"], item["start_living"], item["end_living"]
        require(type(team) is int and team not in outcomes and integer(start, 1) and integer(end) and end <= start)
        for field in ("routing_regiments", "engaged_regiments"):
            require(integer(item[field]))
        require(finite(item["regiment_displacement_m"]) and item["regiment_displacement_m"] >= 0)
        require(item["objective_approach_m"] is None or finite(item["objective_approach_m"]))
        if "start_readiness" in item or "end_readiness" in item:
            for field in ("start_readiness", "end_readiness"):
                require(finite(item.get(field)) and 0 <= item[field] <= 1)
        if "routing_living" in item:
            require(integer(item["routing_living"]) and item["routing_living"] <= end)
        outcomes[team] = item
    require(len(outcomes) == 2 and row["team"] in outcomes)
    return outcomes, task_effect, bool(effects)


def outcome_signals(outcomes, team, use_readiness):
    own = outcomes[team]
    opposing = next(item for other, item in outcomes.items() if other != team)
    if use_readiness:
        return 1.0 - opposing["end_readiness"], own["end_readiness"]
    return 1.0 - opposing["end_living"] / opposing["start_living"], own["end_living"] / own["start_living"]


@dataclass
class Example:
    level: str
    family: str
    team: int
    difference: dict
    utility: float


def matched_example(row):
    require(row["level"] in LEVELS, "unsupported_level")
    require(row.get("eligible", True) is True and not row.get("player_controlled", False), "ineligible")
    observation = observation_at_decision(row)
    baseline, alternative = row["baseline"], row["alternative"]
    base_outcomes, base, base_observed = branch_signals(baseline, row)
    alt_outcomes, alt, alt_observed = branch_signals(alternative, row)
    require({team: item["start_living"] for team, item in base_outcomes.items()} ==
            {team: item["start_living"] for team, item in alt_outcomes.items()})
    require(alternative["candidate"]["tasks"] or alternative["candidate"]["order"] is not None, "ineligible")
    require(baseline["state_hash"] != alternative["state_hash"], "ineffective")
    require(base_observed or alt_observed, "no_follow_through")
    before = candidate_features(observation, baseline["candidate"])
    after = candidate_features(observation, alternative["candidate"])
    difference = {name: after.get(name, 0) - before.get(name, 0) for name in before.keys() | after.keys()}
    difference = {name: value for name, value in difference.items() if value}
    require(all(finite(value) and abs(value) <= 1e12 for value in difference.values()))
    require(difference, "indistinguishable_features")
    use_readiness = all("end_readiness" in item for outcomes in (base_outcomes, alt_outcomes)
                        for item in outcomes.values())
    if use_readiness:
        require(all(item["start_readiness"] == alt_outcomes[team]["start_readiness"]
                    for team, item in base_outcomes.items()))
    base_combat, base_preserve = outcome_signals(base_outcomes, row["team"], use_readiness)
    alt_combat, alt_preserve = outcome_signals(alt_outcomes, row["team"], use_readiness)
    # Readiness already discounts panic. Routing counts are diagnostic.
    utility = .25 * (alt - base) + .35 * (alt_combat - base_combat) + .40 * (alt_preserve - base_preserve)
    require(abs(utility) > 1e-9, "ineffective")
    return Example(row["level"], row["scenario"], row["team"], difference, utility)


def split_family(family):
    bucket = int.from_bytes(hashlib.sha256(f"command-forks/v1/{family}".encode()).digest()[:8], "big") % 10
    return SPLITS[0 if bucket < 6 else 1 if bucket < 8 else 2]


def load(paths):
    records, rejected = [], Counter()
    rejected_by_level = defaultdict(Counter)
    pair_ids, decisions = Counter(), Counter()
    aliases, battle_families = defaultdict(set), defaultdict(set)
    for path in paths:
        with path.open(encoding="utf-8-sig") as source:
            for line in source:
                if not line.strip():
                    continue
                try:
                    row = json.loads(line)
                    key = metadata(row)
                except (KeyError, ValueError, TypeError, OverflowError):
                    rejected["invalid"] += 1
                    continue
                records.append((key, row))
                pair_ids[row["pair_id"]] += 1
                decisions[key] += 1
                aliases[row["split_id"]].add(row["scenario"])
                battle_families[row["battle_id"]].add((row["split_id"], row["scenario"], row["seed"]))
    examples = []
    for key, row in records:
        try:
            require(len(aliases[row["split_id"]]) == len(battle_families[row["battle_id"]]) == 1,
                    "inconsistent_family")
            require(pair_ids[row["pair_id"]] == decisions[key] == 1, "duplicate")
            examples.append(matched_example(row))
        except ValueError as error:
            reason = str(error) if str(error) in REJECTIONS else "invalid"
        except (AttributeError, KeyError, TypeError, OverflowError):
            reason = "invalid"
        else:
            continue
        rejected[reason] += 1
        if row.get("level") in LEVELS:
            rejected_by_level[row["level"]][reason] += 1
    return examples, rejected, rejected_by_level


def readiness(examples, rejected, rejected_by_level):
    report = {"schema_version": 1, "fit_performed": False, "rejected": dict(rejected), "levels": {}}
    groups = {(level, split): [] for level in LEVELS for split in SPLITS}
    for example in examples:
        groups[example.level, split_family(example.family)].append(example)
    for level in LEVELS:
        pairs = {split: len(groups[level, split]) for split in SPLITS}
        families = {split: sorted({item.family for item in groups[level, split]}) for split in SPLITS}
        teams = Counter(item.team for split in SPLITS for item in groups[level, split])
        blockers = [f"missing_effective_{split}_pairs" for split in SPLITS if not pairs[split]]
        if len(families["train"]) < 2:
            blockers.append("need_two_effective_training_families")
        signs = {example.utility > 0 for example in groups[level, "train"]}
        if len(signs) < 2:
            blockers.append("training_pairs_need_both_preference_directions")
        if len(teams) < 2:
            blockers.append("missing_effective_pairs_for_both_sides")
        report["levels"][level] = {"effective_pairs": sum(pairs.values()), "pairs_by_split": pairs,
                                    "families_by_split": families, "pairs_by_team": dict(teams),
                                    "rejected": dict(rejected_by_level[level]), "blockers": blockers}
    report["ready"] = all(not detail["blockers"] for detail in report["levels"].values())
    return groups, report


def fit_rankers(groups, levels=LEVELS):
    # This dependency is loaded only for explicitly authorized fitting.
    import numpy as np

    models = {}
    for level in levels:
        train = groups[level, "train"]
        names = sorted({name for example in train for name in example.difference})

        def matrix(examples):
            return np.array([[item.difference.get(name, 0.0) for name in names] for item in examples])

        features = matrix(train)
        scale = np.maximum(1e-6, np.sqrt(np.mean(features ** 2, axis=0)))
        features = features / scale
        utility = np.array([item.utility for item in train])
        signs = np.sign(utility)
        direction = signs[:, None] * features
        mass = np.abs(utility) / np.abs(utility).sum()
        # Fixed protocol: weighted pairwise logistic loss with L2 regularization.
        # Validation and test metrics are computed after the single fit is frozen.
        penalty = 0.05
        step = 1.0 / (0.25 * np.dot(mass, np.sum(features ** 2, axis=1)) + penalty)
        weights = np.zeros(len(names))
        for _ in range(500):
            probability = np.exp(-np.logaddexp(0, direction @ weights))
            weights += step * (direction.T @ (mass * probability) - penalty * weights)
        weights /= scale
        require(np.isfinite(weights).all())
        metrics = {}
        for split in ("validation", "test"):
            examples = groups[level, split]
            actual = np.array([item.utility for item in examples])
            choose_alt = matrix(examples) @ weights > 0
            measured = np.where(choose_alt, actual, 0)
            metrics[split] = {"pair_count": len(examples), "alternative_selection_rate": float(choose_alt.mean()),
                              "mean_gain_over_recorded": float(measured.mean()),
                              "mean_regret": float((np.maximum(actual, 0) - measured).mean())}
        models[level] = {"scores": dict(zip(names, weights.tolist())), "metrics": metrics}
    return models


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inputs", nargs="+", type=Path, help="command-forks.jsonl inputs")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--dry-run", action="store_true", help="print readiness JSON (default)")
    modes.add_argument("--fit", action="store_true", help="fit offline rankers after readiness checks")
    parser.add_argument("--level", action="append", choices=LEVELS,
                        help="rank to include in a future staged fit; repeat for multiple ranks (default: all)")
    parser.add_argument("--output", type=Path, help="new offline .json artifact, required with --fit")
    args = parser.parse_args(argv)
    try:
        levels = selected_levels(args.level)
    except ValueError as error:
        parser.error(str(error))
    if args.fit != (args.output is not None):
        parser.error("--fit and --output must be supplied together")
    if args.output is not None and (args.output.suffix.lower() != ".json" or args.output.exists()):
        parser.error("--output must be a new .json file")
    try:
        groups, report = readiness(*load(args.inputs))
        report["requested_levels"] = list(levels)
        if args.fit and report["ready"]:
            artifact = {"schema_version": 1, "kind": "offline_command_fork_rankers", "promotion": "manual",
                        "models": fit_rankers(groups, levels)}
            payload = json.dumps(artifact, sort_keys=True, indent=2, allow_nan=False) + "\n"
            with args.output.open("x", encoding="utf-8") as destination:
                destination.write(payload)
            report["fit_performed"] = True
        print(json.dumps(report, sort_keys=True, indent=2))
    except (OSError, ImportError, ValueError) as error:
        parser.exit(2, f"{error}\n")
    return 2 if args.fit and not report["ready"] else 0


if __name__ == "__main__":
    raise SystemExit(main())
