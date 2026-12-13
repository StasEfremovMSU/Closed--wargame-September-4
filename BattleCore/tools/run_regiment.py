"""Collect BattleCore regiment game trials and train an isolated candidate."""

import argparse
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import subprocess
import sys
from tempfile import mkdtemp

from train_regiment import DEFAULT_GPU, GPU_MODELS, SPLITS, require_gpu, write_json


BATTLE_CORE = Path(__file__).resolve().parents[1]
PILOT_TARGET = "battle_regiment_pilot"


def run_command(command, stage):
    try:
        result = subprocess.run(command, check=True, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")
    except subprocess.CalledProcessError as error:
        details = (error.output or "").strip()
        message = f"{stage} failed with exit code {error.returncode}"
        raise RuntimeError(f"{message}\n{details}" if details else message) from error
    if result.stdout:
        print(result.stdout, end="" if result.stdout.endswith("\n") else "\n", flush=True)


def build_pilot(directory, jobs):
    run_command(["cmake", "-S", str(BATTLE_CORE), "-B", str(directory),
                 "-DCMAKE_BUILD_TYPE=Release"], "Configuring BattleCore")
    run_command(["cmake", "--build", str(directory), "--config", "Release", "--target",
                 PILOT_TARGET, "--parallel", str(jobs)], "Building the regiment trial generator")
    filename = PILOT_TARGET + (".exe" if os.name == "nt" else "")
    for path in (directory / "Release" / filename, directory / filename):
        if path.is_file():
            return path
    raise FileNotFoundError(f"Could not find {filename} in {directory}")


def read_report(path):
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
        return value if isinstance(value, dict) else {}
    except (OSError, ValueError):
        return {}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path("runs"), help="parent directory for runs")
    parser.add_argument("--episodes", type=int, default=512)
    parser.add_argument("--epochs", type=int, default=100)
    parser.add_argument("--seed", type=int, default=5070)
    parser.add_argument("--pilot", type=Path, help="existing regiment trial generator executable")
    parser.add_argument("--jobs", type=int, default=4, help="parallel CMake build jobs")
    parser.add_argument("--gpu", choices=GPU_MODELS, default=DEFAULT_GPU,
                        help="required desktop GeForce RTX model (default: %(default)s)")
    args = parser.parse_args(argv)
    if min(args.episodes, args.epochs, args.jobs) <= 0:
        parser.error("--episodes, --epochs, and --jobs must be positive")
    if not 0 <= args.seed < 2**64:
        parser.error("--seed must be an unsigned 64-bit integer")

    try:
        _, device, name = require_gpu(args.gpu)
        if args.pilot is not None and not args.pilot.is_file():
            raise FileNotFoundError(f"Could not find the supplied pilot executable: {args.pilot}")
        root = args.root.resolve()
        root.mkdir(parents=True, exist_ok=True)
        timestamp = datetime.now(timezone.utc).strftime("%Y%m%d-%H%M%SZ")
        run = Path(mkdtemp(prefix=f"regiment-{timestamp}-", dir=root))
    except (OSError, RuntimeError) as error:
        print(error, file=sys.stderr)
        return 1

    report_path = run / "report.json"
    report = {
        "status": "collecting", "device": f"{name} ({device})", "seed": args.seed,
        "epochs": args.epochs, "episodes": dict.fromkeys(SPLITS, 0), "history": [],
        "evaluation": None, "choices": [],
    }
    write_json(report_path, report)
    print(f"Run directory: {run}", flush=True)

    try:
        pilot = args.pilot.resolve() if args.pilot is not None else build_pilot(
            root.parent / "build-regiment", args.jobs)
        run_command([str(pilot), "--out", str(run), "--episodes", str(args.episodes), "--seed",
                     str(args.seed)], "Collecting regiment trials")
        trainer = BATTLE_CORE / "tools" / "train_regiment.py"
        run_command([sys.executable, "-B", str(trainer), "--run", str(run), "--epochs",
                     str(args.epochs), "--seed", str(args.seed), "--gpu", args.gpu],
                    "Training regiment candidate")
        if read_report(report_path).get("status") != "complete" or not (run / "candidate.json").is_file():
            raise RuntimeError("Trainer exited before publishing a completed report and candidate")
    except (OSError, RuntimeError, KeyboardInterrupt) as error:
        report.update(read_report(report_path))
        if report["status"] != "failed":
            report["status"] = "failed"
            report["error"] = str(error) or type(error).__name__
            write_json(report_path, report)
        print(report.get("error") or str(error), file=sys.stderr)
        return 1
    print(f"Candidate: {run / 'candidate.json'}", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
