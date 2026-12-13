"""Train an isolated BattleCore regiment candidate from paired game action trials."""

import argparse
import csv
from dataclasses import dataclass
import json
from math import isfinite
import os
from pathlib import Path
import re
from statistics import mean, pstdev
import sys
from tempfile import NamedTemporaryFile


SPLITS = ("train", "val", "test")
REQUIRED_COLUMNS = {"split", "episode", "action", "baseline", "utility", "own_alive", "enemy_alive", "win"}
GPU_MODELS = ("5070", "5080")
DEFAULT_GPU = "5070"
HIDDEN_SIZE = 24


@dataclass(frozen=True)
class Trial:
    action: str
    baseline: bool
    utility: float
    own_alive: int
    win: int
    features: tuple[float, ...]


@dataclass(frozen=True)
class Episode:
    number: int
    trials: tuple[Trial, ...]
    baseline_index: int


def numeric(row, column, parse=float, check=isfinite):
    try:
        value = parse(row[column])
    except ValueError as error:
        raise ValueError(f"{column} is not a valid number") from error
    if check is not None and not check(value):
        raise ValueError(f"{column} is out of range")
    return value


def read_trials(path):
    episode_rows = {}
    with path.open(newline="", encoding="utf-8-sig") as stream:
        reader = csv.DictReader(stream, strict=True)
        columns = reader.fieldnames or []
        if len(set(columns)) != len(columns) or not REQUIRED_COLUMNS.issubset(columns):
            raise ValueError("CSV header contains duplicate or missing columns")
        features = tuple(column for column in columns if column.startswith("f_"))
        if not features:
            raise ValueError("CSV header needs at least one f_* input column")

        for row in reader:
            try:
                if None in row or None in row.values():
                    raise ValueError("CSV row length differs from the header")
                split = row["split"]
                if split not in SPLITS:
                    raise ValueError("split must be train, val, or test")
                number = numeric(row, "episode", int, None)
                action = row["action"]
                if not action.strip() or not action.isascii() or not action.isprintable():
                    raise ValueError("action must be a nonempty printable ASCII name")
                baseline = numeric(row, "baseline", int, lambda value: value in (0, 1))
                utility = numeric(row, "utility")
                own_alive = numeric(row, "own_alive", int, lambda value: value >= 0)
                numeric(row, "enemy_alive", int, lambda value: value >= 0)
                win = numeric(row, "win", int, lambda value: value in (0, 1))
                inputs = tuple(numeric(row, feature) for feature in features)
                episode_split, trials = episode_rows.setdefault(number, (split, []))
                if split != episode_split:
                    raise ValueError(f"episode {number} appears in multiple splits")
                trials.append(Trial(action, bool(baseline), utility, own_alive, win, inputs))
            except ValueError as error:
                raise ValueError(f"{path.name}:{reader.line_num}: {error}") from error

    splits = {split: [] for split in SPLITS}
    for number, (split, trials) in sorted(episode_rows.items()):
        ordered = tuple(sorted(trials, key=lambda trial: trial.action))
        if len(ordered) < 2:
            raise ValueError(f"episode {number} must contain at least two actions")
        if len({trial.action for trial in ordered}) != len(ordered):
            raise ValueError(f"episode {number} has a duplicate action")
        baselines = [index for index, trial in enumerate(ordered) if trial.baseline]
        if len(baselines) != 1:
            raise ValueError(f"episode {number} must contain exactly one baseline")
        splits[split].append(Episode(number, ordered, baselines[0]))
    for split, episodes in splits.items():
        if not episodes:
            raise ValueError(f"no {split} episodes in {path.name}")
    return features, splits


def normalization(training):
    columns = tuple(zip(*(trial.features for episode in training for trial in episode.trials)))
    return tuple(map(mean, columns)), tuple(pstdev(column) or 1.0 for column in columns)


def training_pairs(training):
    baseline_indices, other_indices, gains, weights = [], [], [], []
    offset = 0
    for episode in training:
        baseline = episode.trials[episode.baseline_index]
        weight = 1.0 / (len(episode.trials) - 1)
        for index, trial in enumerate(episode.trials):
            if index != episode.baseline_index:
                baseline_indices.append(offset + episode.baseline_index)
                other_indices.append(offset + index)
                gains.append(trial.utility - baseline.utility)
                weights.append(weight)
        offset += len(episode.trials)
    return baseline_indices, other_indices, gains, weights


def evaluate(episodes, scores):
    if len(scores) != sum(len(episode.trials) for episode in episodes) or not all(map(isfinite, scores)):
        raise ValueError("evaluation needs one finite score per trial")
    choices, baseline_wins, model_wins, baseline_alive, model_alive = [], [], [], [], []
    offset = 0
    for episode in episodes:
        baseline_index = episode.baseline_index
        selected_index = baseline_index
        for index in range(len(episode.trials)):
            if scores[offset + index] > scores[offset + selected_index]:
                selected_index = index
        baseline = episode.trials[baseline_index]
        selected = episode.trials[selected_index]
        choices.append({"episode": episode.number, "baseline": baseline.action,
                        "selected": selected.action, "gain": selected.utility - baseline.utility})
        baseline_wins.append(baseline.win)
        model_wins.append(selected.win)
        baseline_alive.append(baseline.own_alive)
        model_alive.append(selected.own_alive)
        offset += len(episode.trials)
    return {
        "count": len(choices),
        "gain": mean(choice["gain"] for choice in choices),
        "baseline_win": mean(baseline_wins),
        "model_win": mean(model_wins),
        "baseline_alive": mean(baseline_alive),
        "model_alive": mean(model_alive),
    }, choices


def write_json(path, value):
    body = json.dumps(value, indent=2, ensure_ascii=False, allow_nan=False) + "\n"
    with NamedTemporaryFile(mode="w", encoding="utf-8", newline="\n", dir=path.parent,
                            prefix=f".{path.name}.", suffix=".tmp", delete=False) as stream:
        temporary = Path(stream.name)
        try:
            stream.write(body)
            stream.close()
            os.replace(temporary, path)
        finally:
            temporary.unlink(missing_ok=True)


def cuda_device(torch, gpu=DEFAULT_GPU):
    if gpu not in GPU_MODELS:
        raise ValueError(f"Unsupported GPU model: {gpu}")
    gpu_name = re.compile(rf"(?:NVIDIA )?(?:GeForce )?RTX {gpu}", re.IGNORECASE)
    requirement = f"Training requires CUDA on an NVIDIA GeForce RTX {gpu}"
    if not torch.cuda.is_available():
        raise RuntimeError(f"{requirement}. CUDA is unavailable in this PyTorch installation.")
    names = [torch.cuda.get_device_name(index) for index in range(torch.cuda.device_count())]
    for index, name in enumerate(names):
        if gpu_name.fullmatch(name):
            device = torch.device("cuda", index)
            try:
                probe = torch.ones((16, 16), dtype=torch.float32, device=device)
                result = probe @ probe
                torch.cuda.synchronize(device)
                if result[0, 0].item() != 16.0:
                    raise RuntimeError("CUDA kernel returned an unexpected result")
            except RuntimeError as error:
                raise RuntimeError(f"{name} ({device}) failed the CUDA kernel check: {error}") from error
            return device, name
    raise RuntimeError(f"{requirement}. Visible CUDA devices: {', '.join(names) or 'none'}.")


def require_gpu(gpu=DEFAULT_GPU):
    os.environ["CUBLAS_WORKSPACE_CONFIG"] = ":4096:8"
    try:
        import torch
    except ImportError as error:
        raise RuntimeError(f"Training requires a CUDA-enabled PyTorch installation for the RTX {gpu}") from error

    device, name = cuda_device(torch, gpu)
    return torch, device, name


def fit(run, epochs, seed, report, gpu=DEFAULT_GPU):
    feature_names, splits = read_trials(run / "trials.csv")
    report["episodes"] = {split: len(episodes) for split, episodes in splits.items()}
    write_json(run / "report.json", report)

    torch, device, name = require_gpu(gpu)
    report["device"] = f"{name} ({device})"
    write_json(run / "report.json", report)
    torch.manual_seed(seed)
    torch.use_deterministic_algorithms(True)

    means, scales = normalization(splits["train"])

    def features(episodes):
        normalized = [tuple((value - center) / scale for value, center, scale in zip(
            trial.features, means, scales)) for episode in episodes for trial in episode.trials]
        tensor = torch.tensor(normalized, device=device, dtype=torch.float32)
        if not torch.isfinite(tensor).all().item():
            raise ValueError("normalized features exceed the float32 range")
        return tensor

    train_inputs = features(splits["train"])
    val_inputs = features(splits["val"])
    references, alternatives, gains, weights = training_pairs(splits["train"])
    reference_indices = torch.tensor(references, device=device, dtype=torch.long)
    alternative_indices = torch.tensor(alternatives, device=device, dtype=torch.long)
    targets = torch.tensor(gains, device=device, dtype=torch.float32)
    pair_weights = torch.tensor(weights, device=device, dtype=torch.float32)
    if not torch.isfinite(targets).all().item():
        raise ValueError("paired utility differences exceed the float32 range")

    nn = torch.nn
    model = nn.Sequential(
        nn.Linear(len(feature_names), HIDDEN_SIZE, device=device, dtype=torch.float32),
        nn.ReLU(),
        nn.Linear(HIDDEN_SIZE, 1, device=device, dtype=torch.float32),
    )
    optimizer = torch.optim.AdamW(model.parameters(), lr=0.01)
    best_gain = float("-inf")
    for epoch in range(1, epochs + 1):
        model.train()
        optimizer.zero_grad(set_to_none=True)
        scores = model(train_inputs).flatten()
        differences = scores[alternative_indices] - scores[reference_indices]
        errors = nn.functional.smooth_l1_loss(differences, targets, reduction="none")
        loss = (errors * pair_weights).sum() / len(splits["train"])
        loss_value = loss.item()
        if not isfinite(loss_value):
            raise RuntimeError(f"non-finite training loss at epoch {epoch}")
        loss.backward()
        optimizer.step()

        model.eval()
        with torch.no_grad():
            validation, _ = evaluate(splits["val"], model(val_inputs).flatten().tolist())
        val_gain = validation["gain"]
        if val_gain > best_gain:
            best_gain = val_gain
            best_epoch = epoch
            best_state = {key: value.detach().clone() for key, value in model.state_dict().items()}
        report["history"].append({"epoch": epoch, "loss": loss_value, "val_gain": val_gain})
        write_json(run / "report.json", report)

    model.load_state_dict(best_state)
    with torch.no_grad():
        test_inputs = features(splits["test"])
        report["evaluation"], report["choices"] = evaluate(
            splits["test"], model(test_inputs).flatten().tolist())

    candidate = {
        "schema_version": 1,
        "seed": seed,
        "epoch": best_epoch,
        "feature_names": feature_names,
        "normalization": {"mean": means, "scale": scales},
        "layers": [
            {"weight": layer.weight.detach().tolist(), "bias": layer.bias.detach().tolist(),
             "activation": activation}
            for layer, activation in ((model[0], "relu"), (model[2], "linear"))
        ],
    }
    write_json(run / "candidate.json", candidate)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run", required=True, type=Path, help="directory containing trials.csv")
    parser.add_argument("--epochs", required=True, type=int)
    parser.add_argument("--seed", required=True, type=int)
    parser.add_argument("--gpu", choices=GPU_MODELS, default=DEFAULT_GPU,
                        help="required desktop GeForce RTX model (default: %(default)s)")
    args = parser.parse_args(argv)
    if args.epochs < 1:
        parser.error("--epochs must be positive")
    if not 0 <= args.seed < 2**64:
        parser.error("--seed must be an unsigned 64-bit integer")
    if not args.run.is_dir():
        parser.error("--run must be an existing directory")
    report_path = args.run / "report.json"
    report = {
        "status": "running", "device": None, "seed": args.seed, "epochs": args.epochs,
        "episodes": dict.fromkeys(SPLITS, 0), "history": [], "evaluation": None, "choices": [],
    }
    write_json(report_path, report)
    try:
        fit(args.run, args.epochs, args.seed, report, args.gpu)
    except (Exception, KeyboardInterrupt) as error:
        report["status"] = "failed"
        report["error"] = str(error) or type(error).__name__
        write_json(report_path, report)
        print(report["error"], file=sys.stderr)
        return 1
    report["status"] = "complete"
    write_json(report_path, report)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
