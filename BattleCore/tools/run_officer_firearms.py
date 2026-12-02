"""Prepare or explicitly run the independent FirearmsV3 game-officer experiment."""
import argparse
from collections import Counter
import csv
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from train_officer import digest, write_json

CORE = Path(__file__).resolve().parents[1]
OUT = CORE / "out"
BUILD = OUT / "build/ue-msvc"
CONTENT = CORE.parent / "Unreal/AgeOfBattlesStas/Content/Battle"
ERAS = {"great_northern_war", "napoleonic"}
MODEL = "FirearmsV3.bmlp"
FIT = CORE / "tools/train_officer.py"


def load_profile(binary):
    listing = subprocess.check_output([binary, "list-firearms-v3", CONTENT / "HistoricalPresets"], text=True)
    rows = list(csv.DictReader(listing.splitlines()))
    catalog = {}
    for path in (CONTENT / "HistoricalPresets").glob("*.json"):
        preset = json.loads(path.read_bytes())
        if preset.get("playable_exercise") is True:
            continue
        era = preset["era"]["id"]
        if era in ERAS:
            catalog[preset["terrain"]] = era
    if not rows or len({r["family"] for r in rows}) != len(rows) or {
        r["family"]: r["era"] for r in rows
    } != catalog:
        raise ValueError("Firearms profile and the game's historical map catalog differ")
    for split in ("train", "validation", "holdout"):
        totals = Counter()
        for row in rows:
            if row["split"] == split:
                totals[row["era"]] += int(row["multiplier"])
        if set(totals) != ERAS or len(set(totals.values())) != 1:
            raise ValueError(f"Unbalanced or missing era in {split}")
    if any(row["split"] not in {"train", "validation", "holdout"} for row in rows):
        raise ValueError("Unknown firearms map split")
    return rows


def check_rollouts(path, profile):
    expected = {(r["family"], r["split"]) for r in profile if r["split"] != "holdout"}
    with path.open(newline="", encoding="utf-8") as file:
        observed = {(row["family"], row["split"]) for row in csv.DictReader(file)}
    if observed != expected:
        raise ValueError(f"Unexpected or missing map/split pairs in training CSV: {observed ^ expected}")


def prepare():
    cache = BUILD / "CMakeCache.txt"
    cmake = os.environ.get("AOB_CMAKE") or shutil.which("cmake")
    if not cmake and cache.exists():
        cmake = next((line.partition("=")[2] for line in cache.read_text().splitlines()
                      if line.startswith("CMAKE_COMMAND:INTERNAL=")), None)
    if not cmake:
        raise RuntimeError("Set AOB_CMAKE to cmake.exe or add CMake to PATH.")
    subprocess.run([cmake, "-S", CORE, "-B", BUILD], check=True)
    subprocess.run([cmake, "--build", BUILD, "--config", "Release", "--target",
                    "battle_officer_training", "--parallel", "4"], check=True)
    name = "battle_officer_training" + (".exe" if os.name == "nt" else "")
    binary = next(p for p in (BUILD / "Release" / name, BUILD / name) if p.is_file())
    rows = load_profile(binary)
    python = os.environ.get("AOB_TRAIN_PYTHON")
    if not python:
        git = shutil.which("git")
        common = subprocess.run([git, "rev-parse", "--path-format=absolute", "--git-common-dir"],
                                cwd=CORE, capture_output=True, text=True) if git else None
        roots = [OUT]
        if common and common.returncode == 0:
            roots.append(Path(common.stdout.strip()).parent / "BattleCore/out")
        venv_python = "Scripts/python.exe" if os.name == "nt" else "bin/python"
        python = next((p for root in roots if (p := root / "officer-training-venv" / venv_python).is_file()),
                      sys.executable)
    probe = ("import torch; device = 'cuda' if torch.cuda.is_available() else 'cpu'; "
             "torch.zeros(1, device=device).item(); print(device)")
    device = subprocess.check_output([python, "-c", probe], text=True).strip()
    if device not in {"cuda", "cpu"}:
        raise RuntimeError("PyTorch device check failed")
    print(f"{MODEL}: {len(rows)} maps, {device}.", flush=True)
    return binary, python, device, rows


def evaluate(binary, python, weights, folder, mode, split, rows):
    folder.mkdir()
    shutil.copyfile(weights, folder / "group-policy-v3.txt")
    subprocess.run([binary, f"{mode}-firearms-v3", folder, "128", "4", weights,
                    CONTENT / "HistoricalPresets"], check=True)
    subprocess.run([python, FIT, "summarize", folder, "--schema", "3"], check=True)
    report = json.loads((folder / "evaluation-summary.json").read_bytes())
    expected = {r["family"] for r in rows if r["split"] == split}
    if (report["split"] != split or set(report["families"]) != expected
            or any(f["pairs"] != 128 for f in report["families"].values())
            or report["model_sha256"] != digest(weights)):
        raise ValueError(f"Incomplete {split} evaluation")
    return report


def promotion_checks(candidate, control, policy):
    current = candidate["trained"]["totals"]
    baseline = control[policy]["totals"]
    return {
        "more_completed_tasks": current["mission_success"] > baseline["mission_success"],
        "no_map_regression": all(
            family["trained"]["totals"]["mission_success"] >=
            control["families"][name][policy]["totals"]["mission_success"]
            for name, family in candidate["families"].items()),
        "no_more_friendly_losses": current["blue_lost"] <= baseline["blue_lost"],
        "no_more_early_changes": current["early_order_changes"] <= baseline["early_order_changes"],
    }


def train(binary, python, device, rows):
    root = Path(tempfile.mkdtemp(prefix="FirearmsV3-", dir=OUT))
    print(f"Run directory: {root}", flush=True)
    write_json(root / "profile.json", rows)
    # Each era contributes 288 training starts. The old model supplies no initial weights.
    subprocess.run([binary, "collect-firearms-v3", root, "24", "4", CONTENT / "HistoricalPresets"], check=True)
    check_rollouts(root / "rollouts.csv", rows)
    subprocess.run([python, FIT, "fit", root, "--schema", "3", "--epochs", "500",
                    "--balance", "--device", device], check=True)
    weights = root / "group-policy-v3.txt"
    candidate = root / MODEL
    shutil.copyfile(weights, candidate)
    destination = CONTENT / "GroupPolicies" / MODEL
    previous = None
    if destination.is_file():
        previous = root / "previous.bmlp"
        shutil.copyfile(destination, previous)
    checks = {}
    for split, mode in (("validation", "validate"), ("holdout", "evaluate")):
        report = evaluate(binary, python, candidate, root / split, mode, split, rows)
        controls = evaluate(binary, python, previous, root / ("previous-" + split), mode, split, rows) if previous else report
        checks[split] = promotion_checks(report, controls, "trained" if previous else "fsm")
    write_json(root / "promotion.json", checks)
    if not all(passed for split in checks.values() for passed in split.values()):
        print(f"Training completed. Candidate retained for evaluation: {candidate}\nReports: {root}")
        return
    with tempfile.NamedTemporaryFile(dir=destination.parent, suffix=".tmp", delete=False) as file:
        staged = Path(file.name)
    try:
        shutil.copyfile(candidate, staged)
        os.replace(staged, destination)
    finally:
        staged.unlink(missing_ok=True)
    print(f"Completed: {destination}\nReports: {root}")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--check", action="store_true", help="build and check dependencies and maps")
    mode.add_argument("--run", action="store_true", help="collect, fit, evaluate and install FirearmsV3")
    args = parser.parse_args(argv)
    prepared = prepare()
    if args.run:
        train(*prepared)


if __name__ == "__main__":
    main()
