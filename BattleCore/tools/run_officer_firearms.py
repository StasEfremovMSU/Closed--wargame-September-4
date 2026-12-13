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
NAPOLEONIC_MODEL = "NapoleonicV3.bmlp"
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
    expected = {r["family"]: 128 * int(r["multiplier"]) for r in rows if r["split"] == split}
    if (report["split"] != split or report["families"].keys() != expected.keys()
            or any(f["pairs"] != expected[name] for name, f in report["families"].items())
            or report["model_sha256"] != digest(weights)):
        raise ValueError(f"Incomplete {split} evaluation")
    with (folder / "evaluation.csv").open(newline="", encoding="utf-8") as file:
        report["starts"] = sorted({(row["family"], row["seed"]) for row in csv.DictReader(file)})
    return report


def promotion_checks(candidate, control, policy):
    maps = [(family["trained"]["totals"], control["families"][name][policy]["totals"])
            for name, family in candidate["families"].items()]
    if not maps:
        raise ValueError("Promotion comparison requires paired maps")
    return {
        "more_completed_tasks": sum(current["mission_success"] - baseline["mission_success"]
                                    for current, baseline in maps) > 0,
        "no_map_regression": all(current["mission_success"] >= baseline["mission_success"]
                                 for current, baseline in maps),
        "no_more_friendly_losses": all(current["blue_lost"] <= baseline["blue_lost"]
                                       for current, baseline in maps),
        "no_more_early_changes": all(current["early_order_changes"] <= baseline["early_order_changes"]
                                     for current, baseline in maps),
    }


def policy_files():
    policies = CONTENT / "GroupPolicies"
    return {name: policies / name for name in (MODEL, NAPOLEONIC_MODEL)}


def assess_candidate(binary, python, candidate, root, rows):
    installed = policy_files()
    snapshots = {}
    installed_hashes = {}
    for name, path in installed.items():
        present = path.is_file()
        installed_hashes[name] = digest(path) if present else None
        if present:
            snapshot = root / ("deployed-" + name)
            shutil.copyfile(path, snapshot)
            if digest(snapshot) != installed_hashes[name]:
                raise ValueError(f"Deployed weights changed while being copied: {path}")
            snapshots[name] = snapshot
    active = {era: MODEL if MODEL in snapshots else
              NAPOLEONIC_MODEL if era == "napoleonic" and NAPOLEONIC_MODEL in snapshots else None
              for era in ERAS}
    checks = {"candidate_sha256": digest(candidate), "installed_sha256": installed_hashes,
              "deployed_by_era": active, "splits": {}}
    for split, mode in (("validation", "validate"), ("holdout", "evaluate")):
        report = evaluate(binary, python, candidate, root / split, mode, split, rows)
        controls = {}
        for name in sorted(set(active.values()) - {None}):
            control = evaluate(binary, python, snapshots[name], root / f"{split}-{name}", mode, split, rows)
            if control["starts"] != report["starts"]:
                raise ValueError(f"Candidate and {name} evaluated different {split} starts")
            controls[name] = control
        by_era = checks["splits"][split] = {}
        for era in sorted(ERAS):
            family_names = {row["family"] for row in rows if (row["era"], row["split"]) == (era, split)}

            def era_report(full_report):
                return {"families": {name: full_report["families"][name] for name in sorted(family_names)}}

            trial = era_report(report)
            name = active[era]
            deployed = era_report(controls[name]) if name else trial
            by_era[era] = {
                "deployed": promotion_checks(trial, deployed, "trained" if name else "fsm"),
                "held": promotion_checks(trial, trial, "held"),
                "fsm": promotion_checks(trial, trial, "fsm"),
            }
    checks["passed"] = all(all(control.values()) for split in checks["splits"].values()
                           for era in split.values() for control in era.values())
    write_json(root / "promotion.json", checks)
    return checks


def install_candidate(candidate, checks):
    if not checks["passed"]:
        raise ValueError("FirearmsV3 candidate failed its promotion assessment")
    installed = policy_files()
    current_hashes = {name: digest(path) if path.is_file() else None for name, path in installed.items()}
    if current_hashes != checks["installed_sha256"] or digest(candidate) != checks["candidate_sha256"]:
        raise ValueError("Candidate or deployed weights changed after the assessment")
    destination = installed[MODEL]
    with tempfile.NamedTemporaryFile(dir=destination.parent, suffix=".tmp", delete=False) as file:
        staged = Path(file.name)
    try:
        shutil.copyfile(candidate, staged)
        if digest(staged) != checks["candidate_sha256"]:
            raise ValueError("Candidate changed during installation")
        os.replace(staged, destination)
    finally:
        staged.unlink(missing_ok=True)
    return destination


def train(binary, python, device, rows, install=False):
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
    checks = assess_candidate(binary, python, candidate, root, rows)
    if install and checks["passed"]:
        print(f"Installed: {install_candidate(candidate, checks)}\nReports: {root}")
    else:
        print(f"Promotion checks {'passed' if checks['passed'] else 'failed'}. Candidate: {candidate}\nReports: {root}")
    return checks["passed"]


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--check", action="store_true", help="build and check dependencies and maps")
    mode.add_argument("--run", action="store_true", help="collect, fit and evaluate a FirearmsV3 candidate")
    parser.add_argument("--install", action="store_true", help="install the candidate if all promotion checks pass")
    args = parser.parse_args(argv)
    if args.install and not args.run:
        parser.error("--install requires --run")
    prepared = prepare()
    if args.run:
        passed = train(*prepared, install=args.install)
        return int(args.install and not passed)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
