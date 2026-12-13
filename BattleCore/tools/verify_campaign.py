"""Independently verify and summarize a completed BattleCore campaign holdout."""

import argparse
from collections import defaultdict
import json
from math import isclose, isfinite
from pathlib import Path
import sys

import numpy as np

from train_campaign import Dataset, FieldDataset, MISSIONS, OBJECTIVES, evaluate, summarize
from train_regiment import write_json


FLOAT_TOLERANCE = 1e-12
NORMAL_95 = 1.959963984540054


def read_json(path):
    def invalid_number(token):
        raise ValueError(f"{path.name} contains a nonfinite value: {token}")

    with path.open(encoding="utf-8-sig") as file:
        return json.load(file, parse_constant=invalid_number)


def float32_array(value, shape, description):
    raw = np.asarray(value, dtype=object)
    if raw.shape != shape or any(type(entry) not in (int, float) for entry in raw.flat):
        raise ValueError(f"{description} needs a numeric array of shape {shape}")
    with np.errstate(over="ignore", invalid="ignore"):
        result = raw.astype(np.float32)
    if not np.isfinite(result).all():
        raise ValueError(f"{description} must contain finite float32 values")
    return result


def forward(checkpoint, features, names, report, objective):
    if checkpoint["schema_version"] != 1 or checkpoint["feature_names"] != list(names):
        raise ValueError("checkpoint schema or feature names differ from the campaign data")
    if checkpoint["seed"] != report["seed"] or checkpoint["epoch"] != report["models"][objective]["best_step"]:
        raise ValueError("checkpoint seed or epoch differs from the selected model in the report")

    width = len(names)
    normalization = checkpoint["normalization"]
    means = float32_array(normalization["mean"], (width,), "normalization mean")
    scales = float32_array(normalization["scale"], (width,), "normalization scale")
    if np.any(scales <= 0):
        raise ValueError("normalization scales must be positive")

    hidden, output = checkpoint["layers"]
    if (hidden["activation"], output["activation"]) != ("relu", "linear"):
        raise ValueError("checkpoint requires ReLU and linear layers")
    size = len(hidden["weight"])
    if size < 1:
        raise ValueError("checkpoint requires a nonempty hidden layer")
    first = float32_array(hidden["weight"], (size, width), "hidden weights")
    first_bias = float32_array(hidden["bias"], (size,), "hidden bias")
    second = float32_array(output["weight"], (1, size), "output weights")
    second_bias = float32_array(output["bias"], (1,), "output bias")
    with np.errstate(over="ignore", invalid="ignore", divide="ignore"):
        normalized = (features - means) / scales
        activations = np.maximum(normalized @ first.T + first_bias, np.float32(0))
        scores = (activations @ second.T + second_bias).ravel()
    if not np.isfinite(normalized).all() or not np.isfinite(scores).all():
        raise ValueError("checkpoint produced nonfinite normalized features or scores")
    return scores.tolist()


def selected_trials(episodes, scores):
    """Match the trainer's FSM-first tie and then alphabetical action order."""
    selected = []
    offset = 0
    for episode in episodes:
        count = len(episode.trials)
        episode_scores = scores[offset:offset + count]
        best = max(range(count), key=episode_scores.__getitem__)
        if episode_scores[episode.baseline_index] >= episode_scores[best]:
            best = episode.baseline_index
        selected.append(episode.trials[best])
        offset += count
    return selected


def compare_metrics(reported, recomputed):
    differences = []

    def inspect(expected, actual, path):
        if isinstance(expected, dict) and isinstance(actual, dict):
            for key in sorted(expected.keys() | actual.keys()):
                name = f"{path}.{key}" if path else key
                if key not in expected or key not in actual:
                    differences.append({
                        "path": name, "reported": expected.get(key), "recomputed": actual.get(key),
                        "within_float_tolerance": False,
                    })
                else:
                    inspect(expected[key], actual[key], name)
            return
        numeric = type(expected) in (float, int) and type(actual) in (float, int)
        floating = numeric and type(actual) is float
        if expected == actual and (type(expected) is type(actual) or numeric):
            return
        difference = {"path": path, "reported": expected, "recomputed": actual,
                      "within_float_tolerance": False}
        if floating and isfinite(expected) and isfinite(actual):
            difference["delta"] = actual - expected
            difference["within_float_tolerance"] = isclose(
                actual, expected, abs_tol=FLOAT_TOLERANCE, rel_tol=FLOAT_TOLERANCE,
            )
        differences.append(difference)

    inspect(reported, recomputed, "")
    return {
        "matches_within_tolerance": all(item["within_float_tolerance"] for item in differences),
        "exact_match": not differences,
        "differences": differences,
    }


def paired_measurements(reference, selected, battle_starts=None):
    keys = ("d_gain", "task_score_delta", "combat_effect_delta",
            "enemy_alive_reduction", "own_survival_gain")
    deltas = np.asarray([
        (candidate.rewards[3] - baseline.rewards[3],
         candidate.mission_score - baseline.mission_score,
         candidate.combat - baseline.combat,
         baseline.enemy_alive - candidate.enemy_alive,
         candidate.own_alive - baseline.own_alive)
        for baseline, candidate in zip(reference, selected, strict=True)
    ], dtype=np.float64)
    if battle_starts is not None:
        by_battle = defaultdict(list)
        for start, delta in zip(battle_starts, deltas, strict=True):
            by_battle[start].append(delta)
        deltas = np.asarray([np.mean(group, axis=0) for group in by_battle.values()])
    means = deltas.mean(axis=0)
    count = len(deltas)
    intervals = [None] * len(keys)
    if count > 1:
        half_widths = NORMAL_95 * deltas.std(axis=0, ddof=1) / count**.5
        intervals = np.column_stack((means - half_widths, means + half_widths)).tolist()
    return {key: {"mean": float(value), "ci95": interval}
            for key, value, interval in zip(keys, means, intervals)}


def summarize_group(indices, choices, episodes=None):
    if not indices:
        return {"count": 0, "models": {}, "paired_vs_fsm": {}, "paired_vs_a": {}}
    grouped = {name: [trials[index] for index in indices] for name, trials in choices.items()}
    fsm = grouped["FSM"]
    model_a = grouped["A"]
    starts = [episodes[index].start_id for index in indices] if episodes is not None else None
    return {
        "count": len(indices),
        "models": {
            name: summarize(list(zip(fsm, trials)), OBJECTIVES.index(name) if name != "FSM" else 3)
            for name, trials in grouped.items()
        },
        "paired_vs_fsm": {name: paired_measurements(fsm, grouped[name], starts) for name in OBJECTIVES},
        "paired_vs_a": {name: paired_measurements(model_a, grouped[name], starts) for name in "BCD"},
    }


def verify(data, run, continuation_start):
    report = read_json(run / "report.json")
    if report["status"] != "complete":
        raise ValueError("report.json must describe a complete campaign run")

    field = "provenance" in report
    dataset = FieldDataset(data, report["provenance"]["role"]) if field else Dataset(data)
    dataset.refresh()
    if field:
        if report["provenance"] != dataset.provenance:
            raise ValueError("field data provenance differs from the completed report")
        for key in ("horizon_seconds", "max_switches"):
            if key not in report or report[key] != dataset.simulation[key]:
                raise ValueError(f"field manifest {key} differs from the completed report")
        if "horizon_ticks" in report and report["horizon_ticks"] != dataset.simulation["horizon_ticks"]:
            raise ValueError("field manifest horizon_ticks differs from the completed report")
    if len(dataset.shards) != report["shards"]:
        raise ValueError(f"data has {len(dataset.shards)} shards, report consumed {report['shards']}")
    for split in (("train", "val", "test") if field else ("train", "test")):
        if len(dataset.splits[split]) != report["episodes"][split]:
            raise ValueError(f"data's {split} episode count differs from the completed report")
    # For holdout replay all consumed shards supply test rows. The trainer freezes validation
    # after its initial refresh so its validation count cannot be reconstructed this way.
    episodes = dataset.splits["test"]
    if not episodes:
        raise ValueError("the completed report needs test episodes")
    choices = {"FSM": [episode.trials[episode.baseline_index] for episode in episodes]}
    mission_indices = {name: [] for name in MISSIONS}
    shard_indices = {}
    for index, (episode, baseline) in enumerate(zip(episodes, choices["FSM"])):
        if baseline.mission not in mission_indices:
            raise ValueError(f"unexpected campaign mission: {baseline.mission}")
        mission_indices[baseline.mission].append(index)
        shard_indices.setdefault(episode.number[0], []).append(index)

    with np.errstate(over="ignore", invalid="ignore"):
        features = np.asarray([trial.features for episode in episodes for trial in episode.trials],
                              dtype=np.float32)
    comparisons = {}
    for objective in OBJECTIVES:
        try:
            checkpoint = read_json(run / f"{objective}.json")
            scores = forward(checkpoint, features, dataset.features, report, objective)
            actual = evaluate(episodes, scores, objective)
            comparisons[objective] = compare_metrics(report["models"][objective]["test"], actual)
            choices[objective] = selected_trials(episodes, scores)
        except (ValueError, KeyError, TypeError) as error:
            raise ValueError(f"{objective}.json / model {objective} in report.json: {error}") from error

    def summarize_indices(indices):
        return summarize_group(indices, choices, episodes if field else None)

    assessment = {
        "schema_version": 2 if field else 1,
        "verified": all(check["matches_within_tolerance"] for check in comparisons.values()),
        "comparison_float_tolerance": {"absolute": FLOAT_TOLERANCE, "relative": FLOAT_TOLERANCE},
        "report_comparison": comparisons,
        "reported_action_scope": "overall and per-mission action counts",
        "confidence_interval": {
            "level": .95, "method": ("paired normal approximation over battle means" if field
                                      else "paired normal approximation over test episodes"),
            "undefined_for_fewer_than": 2,
        },
        "scored_split": "test",
        "overall": summarize_indices(range(len(episodes))),
        "missions": {name: summarize_indices(indices) for name, indices in mission_indices.items()},
    }
    if field:
        assessment.update(dataset.simulation)
        assessment["provenance"] = dataset.provenance
        assessment["shards"] = sorted(dataset.shards)
        sources = defaultdict(list)
        continuations = defaultdict(list)
        for index, episode in enumerate(episodes):
            sources[episode.source].append(index)
            continuations[episode.continuation].append(index)
        assessment["sources"] = {name: summarize_indices(indices) for name, indices in sorted(sources.items())}
        assessment["continuations"] = {name: summarize_indices(indices)
                                       for name, indices in sorted(continuations.items())}
    else:
        initial, continuation = [], []
        individual_batches = {}
        for shard, indices in shard_indices.items():
            if int(shard) < continuation_start:
                initial.extend(indices)
            else:
                continuation.extend(indices)
                individual_batches[shard] = summarize_indices(indices)
        assessment["shards"] = sorted(dataset.shards, key=lambda name: (int(Path(name).stem), name))
        assessment["label_batches"] = {
            "continuation_start": continuation_start,
            "initial": summarize_indices(initial),
            "continuation": summarize_indices(continuation),
            "continuation_shards": individual_batches,
        }
    return assessment


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data", required=True, type=Path, help="directory with the consumed CSV shards")
    parser.add_argument("--run", required=True, type=Path, help="directory with report.json and A/B/C/D.json")
    parser.add_argument("--out", required=True, type=Path, help="path for the independent JSON assessment")
    parser.add_argument("--continuation-start", type=int, default=100,
                        help="first numbered shard in the continuation (default: 100)")
    args = parser.parse_args()
    if args.continuation_start < 0:
        parser.error("--continuation-start must be nonnegative")
    try:
        protected = [args.run / name for name in ("report.json", *(f"{name}.json" for name in OBJECTIVES))]
        if args.out.resolve() in {file.resolve() for file in protected}:
            raise ValueError("--out must be distinct from the report and exported models")
        if args.out.resolve().is_relative_to(args.data.resolve()) and (
                args.out.suffix.lower() == ".csv" or args.out.name == "manifest.jsonl"):
            raise ValueError("--out must not overwrite campaign data")
        assessment = verify(args.data, args.run, args.continuation_start)
        args.out.parent.mkdir(parents=True, exist_ok=True)
        write_json(args.out, assessment)
    except (OSError, ValueError, KeyError, TypeError) as error:
        print(f"Campaign verification failed: {error}", file=sys.stderr)
        return 1
    if not assessment["verified"]:
        mismatches = [name for name, check in assessment["report_comparison"].items()
                      if not check["matches_within_tolerance"]]
        print(f"Independent replay differs from the report for {', '.join(mismatches)}. See {args.out}.",
              file=sys.stderr)
        return 1
    print(f"Verified the completed campaign on {assessment['overall']['count']} test episodes.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
