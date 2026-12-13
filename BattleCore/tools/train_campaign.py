"""Compare four learned officer scorers in BattleCore's simulated campaign."""

import argparse
from collections import Counter, defaultdict
import csv
from dataclasses import dataclass, replace
from hashlib import sha256
import json
from math import isfinite
from pathlib import Path
import re
from statistics import mean
import sys
from time import monotonic

from train_regiment import HIDDEN_SIZE, REQUIRED_COLUMNS, SPLITS, normalization, numeric, require_gpu, write_json


OBJECTIVES = "ABCD"
REWARD_COLUMNS = ("mission_score", "combat", "preserve", "rout", "support", "speed", "penalty", "brigade", "army")
SHARD_NAME = re.compile(r"[0-9]{4,}\.csv")
HIERARCHY = {
    "regiment": (.60, .25, .15),
    "group": (.20, .55, .25),
    "general": (.05, .20, .75),
}
REFRESH_SECONDS = 20.0
VALIDATION_SECONDS = 3.0
BATCH_PAIRS = 1024
MISSIONS = ("attack", "defend", "support", "withdraw", "reserve")
FIELD_SELECTION_FRACTIONS = (.25, .50, .75, 1.0)
FIELD_TICKS_PER_SECOND = 20  # RegimentCampaign.cpp


@dataclass(frozen=True)
class Trial:
    action: str
    baseline: bool
    utility: float
    own_alive: int
    enemy_alive: int
    win: int
    mission: str
    mission_score: float
    combat: float
    preserve: float
    penalty: float
    features: tuple[float, ...]
    rewards: tuple[float, ...]
    task_success: bool | None = None


@dataclass(frozen=True)
class Episode:
    number: tuple[str, int]
    trials: tuple[Trial, ...]
    baseline_index: int
    start_id: str = ""
    source: str = ""
    continuation: str = ""


def hierarchy_reward(role, regiment, brigade, army):
    return sum(weight * score for weight, score in zip(HIERARCHY[role], (regiment, brigade, army)))


def read_shard(path, manifest=None):
    episode_rows = {}
    with path.open(newline="", encoding="utf-8-sig") as stream:
        reader = csv.DictReader(stream, strict=True)
        columns = reader.fieldnames or []
        required = REQUIRED_COLUMNS.union(REWARD_COLUMNS, {"mission"})
        if len(set(columns)) != len(columns) or not required.issubset(columns):
            raise ValueError(f"{path.name}: CSV header contains duplicate or missing columns")
        features = tuple(column for column in columns if column.startswith("f_"))
        if not features:
            raise ValueError(f"{path.name}: CSV header needs at least one f_* input column")
        for row in reader:
            try:
                if None in row or None in row.values():
                    raise ValueError("CSV row length differs from the header")
                split = row["split"]
                if split not in SPLITS:
                    raise ValueError("split must be train, val, or test")
                number = numeric(row, "episode", int, None)
                action, mission = row["action"], row["mission"]
                if not action.strip() or not action.isascii() or not action.isprintable():
                    raise ValueError("action must be a nonempty printable ASCII name")
                if not mission.strip():
                    raise ValueError("mission must be nonempty")
                baseline = numeric(row, "baseline", int, lambda value: value in (0, 1))
                utility = numeric(row, "utility")
                own_alive = numeric(row, "own_alive", int, lambda value: value >= 0)
                enemy_alive = numeric(row, "enemy_alive", int, lambda value: value >= 0)
                win = numeric(row, "win", int, lambda value: value in (0, 1))
                task, combat, preserve, rout, support, speed, penalty, brigade, army = (
                    numeric(row, column) for column in REWARD_COLUMNS
                )
                combat_reward = .65 * combat + .15 * preserve + .10 * rout + .05 * support + .05 * speed - penalty
                mission_reward = .65 * task + .15 * preserve + .10 * support + .10 * speed - penalty
                regiment = .30 * task + .25 * combat + .15 * preserve + .10 * rout + .10 * support + .10 * speed - penalty
                role, task_success = "regiment", None
                if manifest is not None:
                    fork = manifest.get(number)
                    if fork is None or (split, mission) != (fork["split"], fork["assignment"]):
                        raise ValueError(f"episode {number} disagrees with its manifest")
                    if action not in fork["branches"] or bool(baseline) != (action == "fsm"):
                        raise ValueError(f"episode {number} has an unexpected action or baseline")
                    role = fork["role"]
                    task_success = fork["branches"][action]["task_success"]
                rewards = (utility, combat_reward, mission_reward, hierarchy_reward(role, regiment, brigade, army))
                inputs = tuple(numeric(row, feature) for feature in features)
                episode_split, trials = episode_rows.setdefault(number, (split, []))
                if split != episode_split:
                    raise ValueError(f"episode {number} appears in multiple splits")
                trials.append(Trial(action, bool(baseline), utility, own_alive, enemy_alive, win,
                                    mission, task, combat, preserve, penalty, inputs, rewards, task_success))
            except ValueError as error:
                raise ValueError(f"{path.name}:{reader.line_num}: {error}") from error

    splits = {split: [] for split in SPLITS}
    if manifest is not None and set(episode_rows) != set(manifest):
        raise ValueError(f"{path}: manifest and trial episode sets differ")
    for number, (split, trials) in sorted(episode_rows.items()):
        ordered = tuple(sorted(trials, key=lambda trial: trial.action))
        if len(ordered) < 2 or len({trial.action for trial in ordered}) != len(ordered):
            raise ValueError(f"{path.name}: episode {number} needs at least two distinct actions")
        baselines = [index for index, trial in enumerate(ordered) if trial.baseline]
        if len(baselines) != 1:
            raise ValueError(f"{path.name}: episode {number} needs exactly one baseline")
        if len({trial.mission for trial in trials}) != 1:
            raise ValueError(f"{path.name}: episode {number} has conflicting missions")
        if manifest is not None and set(manifest[number]["branches"]) != {trial.action for trial in ordered}:
            raise ValueError(f"{path}: episode {number} has incomplete trial branches")
        splits[split].append(Episode((path.stem, number), ordered, baselines[0]))
    return features, splits


class Dataset:
    def __init__(self, directory):
        self.directory = directory
        self.features = ()
        self.splits = {split: [] for split in SPLITS}
        self.shards = set()

    def refresh(self):
        new_shards = sorted(
            (path for path in self.directory.iterdir() if SHARD_NAME.fullmatch(path.name)
             and path.is_file() and path.name not in self.shards),
            key=lambda path: (int(path.stem), path.stem),
        )
        initial = not self.shards
        for path in new_shards:
            features, splits = read_shard(path)
            if self.features and features != self.features:
                raise ValueError(f"{path.name}: feature columns differ from the initial shard")
            self.features = features
            for split in SPLITS:
                # The initial validation set stays fixed so all checkpoints are comparable.
                if initial or split != "val":
                    self.splits[split].extend(splits[split])
            self.shards.add(path.name)
        return bool(new_shards)


def read_field_manifest(path):
    entries = {}
    with path.open(encoding="utf-8-sig") as file:
        for line_num, line in enumerate(file, 1):
            try:
                row = json.loads(line)
                if type(row["schema_version"]) is not int or row["schema_version"] != 1:
                    raise ValueError("unsupported schema version")
                for key in ("episode", "scenario_seed", "actor_node", "decision_tick", "horizon_ticks"):
                    if type(row[key]) is not int or row[key] < 0:
                        raise ValueError(f"{key} must be a nonnegative integer")
                if not all(row[key] for key in ("actor_node", "decision_tick", "horizon_ticks")):
                    raise ValueError("field decisions require a live actor, decision tick and horizon")
                if "max_switches" in row and (type(row["max_switches"]) is not int or row["max_switches"] < 0):
                    raise ValueError("max_switches must be a nonnegative integer")
                for key in ("start_id", "source", "scenario", "continuation", "intervention"):
                    if not isinstance(row[key], str) or not row[key].strip():
                        raise ValueError(f"{key} must be a nonempty string")
                if row["split"] not in SPLITS or row["role"] not in HIERARCHY or row["assignment"] not in MISSIONS:
                    raise ValueError("unknown split, role or assignment")
                for key in ("eligible", "panic", "player_controlled"):
                    if type(row[key]) is not bool:
                        raise ValueError(f"{key} must be a boolean")
                branches = row["branches"]
                if not isinstance(branches, dict) or "fsm" not in branches or len(branches) < 2:
                    raise ValueError("exactly one FSM baseline and at least one alternative are required")
                for branch in branches.values():
                    if type(branch["task_success"]) is not bool:
                        raise ValueError("task_success must be a boolean")
                if row["episode"] in entries:
                    raise ValueError("duplicate episode")
                entries[row["episode"]] = row
            except (TypeError, KeyError, ValueError) as error:
                raise ValueError(f"{path}:{line_num}: {error}") from error
    return entries


class FieldDataset(Dataset):
    """Freeze a directory of field batches and enforce one split per battle."""

    def __init__(self, directory, role):
        super().__init__(directory)
        self.role = role
        self.simulation = {"horizon_ticks": None, "horizon_seconds": None, "max_switches": None}
        self.provenance = {"schema_version": 1, "role": role, "features": [], "shards": {},
                           "exclusions": {}, "cohorts": {}}

    def refresh(self):
        if self.shards:
            return False
        directories = [self.directory, *sorted(path for path in self.directory.iterdir() if path.is_dir())]
        start_splits, seed_splits, decisions = {}, {}, set()
        horizons, switch_limits = set(), set()
        excluded, cohorts = Counter(), defaultdict(Counter)
        for path in directories:
            csv_path, manifest_path = path / "trials.csv", path / "manifest.jsonl"
            if not (csv_path.exists() or manifest_path.exists()):
                continue
            batch = path.relative_to(self.directory).as_posix()
            manifest = read_field_manifest(manifest_path)
            horizons.update(info["horizon_ticks"] for info in manifest.values())
            switch_limits.update(info.get("max_switches") for info in manifest.values())
            if len(horizons) > 1:
                raise ValueError("field batches must use one simulation horizon")
            features, splits = read_shard(csv_path, manifest)
            self.provenance["shards"][batch] = {
                file.name: sha256(file.read_bytes()).hexdigest() for file in (csv_path, manifest_path)
            }
            self.shards.add(batch)
            for split, episodes in splits.items():
                for episode in episodes:
                    info = manifest[episode.number[1]]
                    start, source, continuation = (info[key] for key in ("start_id", "source", "continuation"))
                    seed_key = (info["scenario"], info["scenario_seed"])
                    if (start_splits.setdefault(start, split) != split or
                            seed_splits.setdefault(seed_key, split) != split):
                        raise ValueError(f"battle {start} appears in multiple splits")
                    key = (start, info["role"], info["actor_node"], info["decision_tick"], continuation)
                    if key in decisions:
                        raise ValueError(f"duplicate decision in battle {start}")
                    decisions.add(key)
                    if info["panic"] or info["player_controlled"] or not info["eligible"]:
                        excluded["panic" if info["panic"] else
                                 "player_controlled" if info["player_controlled"] else "ineligible"] += 1
                        continue
                    if info["role"] != self.role:
                        excluded["other_role"] += 1
                        continue
                    if self.features and features != self.features:
                        raise ValueError(f"{path}: field feature columns differ for role {self.role}")
                    self.features = features
                    self.splits[split].append(replace(episode, number=(batch, episode.number[1]),
                                                      start_id=start, source=source, continuation=continuation))
                    cohorts[split][(source, continuation)] += 1
        self.provenance["features"] = list(self.features)
        if horizons:
            ticks = next(iter(horizons))
            self.simulation = {
                "horizon_ticks": ticks, "horizon_seconds": ticks / FIELD_TICKS_PER_SECOND,
                "max_switches": next(iter(switch_limits)) if len(switch_limits) == 1 else None,
            }
        self.provenance["exclusions"] = dict(sorted(excluded.items()))
        self.provenance["cohorts"] = {
            split: [{"source": source, "continuation": continuation, "episodes": count}
                    for (source, continuation), count in sorted(cohorts[split].items())]
            for split in SPLITS
        }
        return bool(self.shards)


def training_pairs(training):
    references, alternatives, gains, weights = [], [], [], []
    offset = 0
    for episode in training:
        baseline = episode.trials[episode.baseline_index]
        weight = 1.0 / (len(episode.trials) - 1)
        for index, trial in enumerate(episode.trials):
            if index != episode.baseline_index:
                references.append(offset + episode.baseline_index)
                alternatives.append(offset + index)
                gains.append(tuple(value - reference for value, reference in zip(trial.rewards, baseline.rewards)))
                weights.append(weight)
        offset += len(episode.trials)
    return references, alternatives, gains, weights


def summarize(choices, objective):
    baselines, selected = zip(*choices)
    result = {
        "count": len(choices),
        "d_gain": mean(trial.rewards[3] - baseline.rewards[3] for baseline, trial in choices),
        "objective_gain": mean(trial.rewards[objective] - baseline.rewards[objective] for baseline, trial in choices),
        "utility_gain": mean(trial.utility - baseline.utility for baseline, trial in choices),
        "mission_score": mean(trial.mission_score for trial in selected),
        "baseline_mission_score": mean(trial.mission_score for trial in baselines),
        "combat": mean(trial.combat for trial in selected),
        "baseline_combat": mean(trial.combat for trial in baselines),
        "preservation": mean(trial.preserve for trial in selected),
        "baseline_preservation": mean(trial.preserve for trial in baselines),
        "win_rate": mean(trial.win for trial in selected),
        "baseline_win_rate": mean(trial.win for trial in baselines),
        "own_alive": mean(trial.own_alive for trial in selected),
        "baseline_own_alive": mean(trial.own_alive for trial in baselines),
        "enemy_alive": mean(trial.enemy_alive for trial in selected),
        "baseline_enemy_alive": mean(trial.enemy_alive for trial in baselines),
        "enemy_alive_reduction": mean(baseline.enemy_alive - trial.enemy_alive for baseline, trial in choices),
        "penalty_total": sum(trial.penalty for trial in selected),
        "baseline_penalty_total": sum(trial.penalty for trial in baselines),
        "actions": dict(sorted(Counter(trial.action for trial in selected).items())),
        "baseline_actions": dict(sorted(Counter(trial.action for trial in baselines).items())),
    }
    if selected[0].task_success is None:
        result["fully_scored_rate"] = mean(trial.mission_score >= 1.0 for trial in selected)
        result["baseline_fully_scored_rate"] = mean(trial.mission_score >= 1.0 for trial in baselines)
    else:
        result["task_success_rate"] = mean(trial.task_success for trial in selected)
        result["baseline_task_success_rate"] = mean(trial.task_success for trial in baselines)
    return result


def evaluate(episodes, scores, objective, by_mission=True):
    if len(scores) != sum(len(episode.trials) for episode in episodes) or not all(map(isfinite, scores)):
        raise ValueError("evaluation needs one finite score per trial")
    choices, missions = [], {}
    cohorts, sources, continuations, starts = (defaultdict(list) for _ in range(4))
    offset = 0
    for episode in episodes:
        best = episode.baseline_index
        for index in range(len(episode.trials)):
            if scores[offset + index] > scores[offset + best]:
                best = index
        baseline, selected = episode.trials[episode.baseline_index], episode.trials[best]
        choices.append((baseline, selected))
        if by_mission:
            missions.setdefault(baseline.mission, []).append((baseline, selected))
        if episode.start_id:
            pair = (baseline, selected)
            cohort = (episode.source, episode.continuation)
            cohorts[cohort].append(pair)
            sources[episode.source].append(pair)
            continuations[episode.continuation].append(pair)
            starts[(*cohort, episode.start_id)].append(pair)
        offset += len(episode.trials)
    objective_index = OBJECTIVES.index(objective)
    result = summarize(choices, objective_index)
    if by_mission:
        result["missions"] = {name: summarize(group, objective_index) for name, group in sorted(missions.items())}
    if starts:
        # A battle with many eligible forks cannot dominate checkpoint selection.
        gains = defaultdict(list)
        for (source, continuation, _), battle in starts.items():
            gains[source, continuation].append(mean(
                trial.rewards[objective_index] - baseline.rewards[objective_index] for baseline, trial in battle
            ))
        result["selection_gain"] = mean(mean(values) for values in gains.values())
        result["battle_starts"] = len({episode.start_id for episode in episodes})
        if by_mission:
            def detail(group):
                by_task = defaultdict(list)
                for pair in group:
                    by_task[pair[0].mission].append(pair)
                return {**summarize(group, objective_index), "missions": {
                    task: summarize(pairs, objective_index) for task, pairs in sorted(by_task.items())
                }}

            result["sources"] = {name: detail(group) for name, group in sorted(sources.items())}
            result["continuations"] = {name: detail(group) for name, group in sorted(continuations.items())}
            result["cohorts"] = {source: {
                continuation: detail(group) for (other, continuation), group in sorted(cohorts.items())
                if source == other
            } for source in sorted(sources)}
    return result


def improves_validation(metrics, best):
    key = "selection_gain" if "selection_gain" in metrics else "d_gain"
    return best is None or metrics[key] > best[key]


def candidate_json(model, seed, step, feature_names, means, scales):
    return {
        "schema_version": 1,
        "seed": seed,
        "epoch": step,
        "feature_names": feature_names,
        "normalization": {"mean": means, "scale": scales},
        "layers": [
            {"weight": layer.weight.detach().tolist(), "bias": layer.bias.detach().tolist(),
             "activation": activation}
            for layer, activation in ((model[0], "relu"), (model[2], "linear"))
        ],
    }


def inspect_dataset(dataset, report):
    dataset.refresh()
    for split, episodes in dataset.splits.items():
        if not episodes:
            raise ValueError(f"initial data needs at least one {split} episode")
    report["episodes"] = {split: len(episodes) for split, episodes in dataset.splits.items()}
    report["shards"] = len(dataset.shards)
    if isinstance(dataset, FieldDataset):
        report.update(dataset.simulation)
        report["provenance"] = dataset.provenance
        report["selection_fractions"] = list(FIELD_SELECTION_FRACTIONS)


def fit(dataset, run, seconds, seed, report, gpu):
    inspect_dataset(dataset, report)
    field = isinstance(dataset, FieldDataset)
    torch, device, name = require_gpu(gpu)
    report["device"] = f"{name} ({device})"
    torch.use_deterministic_algorithms(True)
    random = torch.Generator(device=device).manual_seed(seed)
    means, scales = normalization(dataset.splits["train"])

    def features(episodes):
        values = [trial.features for episode in episodes for trial in episode.trials]
        tensor = torch.tensor(values, device=device, dtype=torch.float32)
        tensor = (tensor - means_tensor) / scales_tensor
        if not torch.isfinite(tensor).all().item():
            raise ValueError("normalized features exceed the float32 range")
        return tensor

    means_tensor = torch.tensor(means, device=device, dtype=torch.float32)
    scales_tensor = torch.tensor(scales, device=device, dtype=torch.float32)
    val_inputs = features(dataset.splits["val"])

    def train_data():
        inputs = features(dataset.splits["train"])
        references, alternatives, gains, weights = training_pairs(dataset.splits["train"])
        refs = torch.tensor(references, device=device, dtype=torch.long)
        alts = torch.tensor(alternatives, device=device, dtype=torch.long)
        targets = torch.tensor(gains, device=device, dtype=torch.float32)
        pair_weights = torch.tensor(weights, device=device, dtype=torch.float32)
        if not torch.isfinite(targets).all().item():
            raise ValueError("paired reward differences exceed the float32 range")
        report["episodes"] = {split: len(episodes) for split, episodes in dataset.splits.items()}
        report["shards"] = len(dataset.shards)
        report["training_pairs"] = len(references)
        return inputs, refs, alts, targets, pair_weights

    inputs, refs, alts, targets, weights = train_data()
    # Fix all four target scales on the initial train set. This preserves each objective's
    # ordering while making the shared optimizer suitable for raw and normalized rewards.
    target_scale = targets.abs().amax(dim=0).clamp(min=1.0)
    models, optimizers = {}, {}
    nn = torch.nn
    for objective in OBJECTIVES:
        torch.manual_seed(seed)
        model = nn.Sequential(
            nn.Linear(len(dataset.features), HIDDEN_SIZE, device=device, dtype=torch.float32),
            nn.ReLU(),
            nn.Linear(HIDDEN_SIZE, 1, device=device, dtype=torch.float32),
        )
        models[objective] = model
        optimizers[objective] = torch.optim.AdamW(model.parameters(), lr=.003)
    best = {}

    def validate(step, elapsed):
        history = {"elapsed_seconds": elapsed, "steps_per_model": step, "models": {}}
        with torch.no_grad():
            for objective, model in models.items():
                scores = model(val_inputs).flatten().tolist()
                metrics = evaluate(dataset.splits["val"], scores, objective, by_mission=False)
                result = report["models"][objective]

                history["models"][objective] = {
                    "d_gain": metrics["d_gain"], "objective_gain": metrics["objective_gain"],
                    "training_loss": losses[objective].item(),
                }
                if field:
                    history["models"][objective]["selection_gain"] = metrics["selection_gain"]
                if not isfinite(history["models"][objective]["training_loss"]):
                    raise RuntimeError(f"non-finite training loss for {objective} at step {step}")
                if not improves_validation(metrics, result["best_validation"]):
                    continue
                write_json(run / f"{objective}.json",
                           candidate_json(model, seed, step, dataset.features, means, scales))
                best[objective] = {key: value.detach().clone() for key, value in model.state_dict().items()}
                result["best_step"] = step
                result["best_validation"] = metrics
        report["history"].append(history)

    write_json(run / "report.json", report)
    torch.cuda.synchronize(device)
    started = monotonic()
    elapsed = 0.0
    next_refresh = REFRESH_SECONDS
    next_validation = seconds * FIELD_SELECTION_FRACTIONS[0] if field else 0.0
    step, scored_step = 0, 0
    losses = {}
    while elapsed < seconds:
        sample = torch.randint(len(refs), (min(len(refs), BATCH_PAIRS),), generator=random, device=device)
        paired = torch.cat((inputs[alts[sample]], inputs[refs[sample]]), dim=0)
        expected = targets[sample] / target_scale
        sample_weights = weights[sample]
        for objective_index, (objective, model) in enumerate(models.items()):
            optimizer = optimizers[objective]
            optimizer.zero_grad(set_to_none=True)
            selected, baseline = model(paired).flatten().chunk(2)
            errors = nn.functional.smooth_l1_loss(selected - baseline, expected[:, objective_index], reduction="none")
            loss = (errors * sample_weights).sum() / sample_weights.sum()
            loss.backward()
            optimizer.step()
            losses[objective] = loss.detach()
        step += 1
        torch.cuda.synchronize(device)
        elapsed = monotonic() - started
        if elapsed >= next_validation:
            validate(step, elapsed)
            scored_step = step
            next_validation = (next((seconds * fraction for fraction in FIELD_SELECTION_FRACTIONS
                                     if seconds * fraction > elapsed), float("inf"))
                               if field else elapsed + VALIDATION_SECONDS)
            report["elapsed_seconds"] = elapsed
            report["steps_per_model"] = step
            write_json(run / "report.json", report)
        elapsed = monotonic() - started
        if not field and next_refresh <= elapsed < seconds:
            if dataset.refresh():
                inputs, refs, alts, targets, weights = train_data()
            next_refresh = elapsed + REFRESH_SECONDS
            elapsed = monotonic() - started

    if scored_step != step:
        validate(step, elapsed)
    report["elapsed_seconds"] = elapsed
    report["steps_per_model"] = step
    # Keep the selected checkpoints fixed before any test set scoring.
    test_inputs = features(dataset.splits["test"])
    with torch.no_grad():
        for objective, model in models.items():
            model.load_state_dict(best[objective])
            scores = model(test_inputs).flatten().tolist()
            report["models"][objective]["test"] = evaluate(dataset.splits["test"], scores, objective)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data", required=True, type=Path, help="directory with numbered CSV shards or field batches")
    parser.add_argument("--run", required=True, type=Path, help="directory for model checkpoints and report")
    parser.add_argument("--seconds", default=3600, type=float, help="shared wall-clock training budget")
    parser.add_argument("--horizon-seconds", default=600, type=int,
                        help="simulation horizon used to generate the input shards")
    parser.add_argument("--max-switches", default=30, type=int,
                        help="switch cap used to generate the input shards")
    parser.add_argument("--seed", default=771, type=int)
    parser.add_argument("--gpu", choices=("5080",), default="5080")
    parser.add_argument("--field", action="store_true", help="use trials.csv and manifest.jsonl field batches")
    parser.add_argument("--role", choices=tuple(HIERARCHY), default="regiment", help="officer role for --field")
    parser.add_argument("--dry-run", action="store_true", help="validate and count data without fitting any weights")
    parser.add_argument("--fit", action="store_true", help="explicitly enable fitting with --field")
    args = parser.parse_args(argv)
    if args.field and args.fit == args.dry_run:
        parser.error("--field requires exactly one of --dry-run or --fit")
    if args.fit and not args.field:
        parser.error("--fit requires --field")
    if not isfinite(args.seconds) or args.seconds <= 0.0:
        parser.error("--seconds must be positive and finite")
    if args.horizon_seconds <= 0:
        parser.error("--horizon-seconds must be positive")
    if args.max_switches < 0:
        parser.error("--max-switches must be non-negative")
    if not 0 <= args.seed < 2**64:
        parser.error("--seed must be an unsigned 64-bit integer")
    if not args.data.is_dir():
        parser.error("--data must be an existing directory")
    args.run.mkdir(parents=True, exist_ok=True)
    report_path = args.run / "report.json"
    report = {
        "status": "running", "device": None, "seed": args.seed, "budget_seconds": args.seconds,
        "horizon_seconds": None if args.field else args.horizon_seconds,
        "max_switches": None if args.field else args.max_switches,
        "elapsed_seconds": 0.0, "steps_per_model": 0, "episodes": dict.fromkeys(SPLITS, 0),
        "shards": 0, "training_pairs": 0, "history": [],
        "models": {objective: {"best_step": None, "best_validation": None, "test": None}
                   for objective in OBJECTIVES},
    }
    write_json(report_path, report)
    try:
        dataset = FieldDataset(args.data, args.role) if args.field else Dataset(args.data)
        if args.dry_run:
            inspect_dataset(dataset, report)
            report["training_pairs"] = sum(len(ep.trials) - 1 for ep in dataset.splits["train"])
        else:
            fit(dataset, args.run, args.seconds, args.seed, report, args.gpu)
    except (Exception, KeyboardInterrupt) as error:
        report["status"] = "failed"
        report["error"] = str(error) or type(error).__name__
        write_json(report_path, report)
        print(report["error"], file=sys.stderr)
        return 1
    report["status"] = "dry_run" if args.dry_run else "complete"
    write_json(report_path, report)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
