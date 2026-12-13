from io import StringIO
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
try:
    import run_regiment
except ModuleNotFoundError as error:
    if error.name != "run_regiment":
        raise
    run_regiment = None


class RegimentLauncherTests(unittest.TestCase):
    def setUp(self):
        self.assertIsNotNone(run_regiment, "regiment launcher is missing")
        self.temporary = TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name) / "runs"
        self.pilot = self.root.parent / "pilot"
        self.pilot.touch()
        for stream in ("stdout", "stderr"):
            patcher = patch(f"sys.{stream}", new=StringIO())
            patcher.start()
            self.addCleanup(patcher.stop)

    def test_preflight_failure_creates_no_run_and_starts_no_subprocess(self):
        with patch.object(run_regiment, "require_gpu", side_effect=RuntimeError("CUDA unavailable")), \
                patch.object(subprocess, "run", side_effect=AssertionError("unexpected subprocess")):
            self.assertEqual(run_regiment.main(["--root", str(self.root)]), 1)
        self.assertFalse(self.root.exists())
        self.assertIn("CUDA unavailable", sys.stderr.getvalue())

    def test_explicit_pilot_creates_distinct_runs_and_starts_training_after_collecting(self):
        commands = []

        def execute(command, **kwargs):
            commands.append(command)
            if command[0] == str(self.pilot):
                run = Path(command[2])
                report = json.loads((run / "report.json").read_text(encoding="utf-8"))
                self.assertEqual(report["status"], "collecting")
                self.assertEqual(command[3:], ["--episodes", "12", "--seed", "123"])
                (run / "trials.csv").touch()
            else:
                self.assertEqual(command[:2], [sys.executable, "-B"])
                self.assertEqual(Path(command[2]).name, "train_regiment.py")
                run = Path(command[4])
                self.assertTrue((run / "trials.csv").exists())
                self.assertEqual(command[5:9], ["--epochs", "5", "--seed", "123"])
                (run / "candidate.json").touch()
                (run / "report.json").write_text('{"status":"complete"}', encoding="utf-8")
            return subprocess.CompletedProcess(command, 0, stdout="")

        with patch.object(run_regiment, "require_gpu", return_value=(None, "cuda:0", "RTX 5070")) as probe, \
                patch.object(subprocess, "run", side_effect=execute):
            args = ["--root", str(self.root), "--pilot", str(self.pilot), "--episodes", "12",
                    "--epochs", "5", "--seed", "123"]
            self.assertEqual(run_regiment.main(args), 0)
            self.assertEqual(run_regiment.main(args + ["--gpu", "5080"]), 0)
        self.assertEqual([call.args for call in probe.call_args_list], [("5070",), ("5080",)])
        self.assertEqual(commands[1][9:], ["--gpu", "5070"])
        self.assertEqual(commands[3][9:], ["--gpu", "5080"])
        self.assertEqual(len(commands), 4)
        self.assertEqual(len(list(self.root.iterdir())), 2)

    def test_missing_pilot_builds_release_and_preserves_collection_failure(self):
        commands = []
        build = self.root.parent / "build-regiment"
        pilot = build / "Release" / "battle_regiment_pilot"

        def execute(command, **kwargs):
            commands.append(command)
            if command[:2] == ["cmake", "--build"]:
                pilot.parent.mkdir(parents=True)
                pilot.touch()
                pilot.with_suffix(".exe").touch()
            elif command[0] != "cmake":
                raise subprocess.CalledProcessError(8, command, output="pilot rejected trial options")
            return subprocess.CompletedProcess(command, 0, stdout="")

        with patch.object(run_regiment, "require_gpu", return_value=(None, "cuda:0", "RTX 5070")), \
                patch.object(subprocess, "run", side_effect=execute):
            self.assertEqual(run_regiment.main(["--root", str(self.root), "--jobs", "8"]), 1)
        self.assertEqual(len(commands), 3)
        self.assertEqual(commands[0][-1], "-DCMAKE_BUILD_TYPE=Release")
        self.assertEqual(commands[1], ["cmake", "--build", str(build), "--config", "Release",
                                       "--target", "battle_regiment_pilot", "--parallel", "8"])
        run, = self.root.iterdir()
        report = json.loads((run / "report.json").read_text(encoding="utf-8"))
        self.assertEqual(report["status"], "failed")
        self.assertIn("pilot rejected trial options", report["error"])

    def test_actual_trainer_failure_report_survives_launcher_error_handling(self):
        def execute(command, **kwargs):
            if command[0] == sys.executable:
                (Path(command[4]) / "report.json").write_text(
                    '{"status":"failed","error":"CUDA kernel failed"}', encoding="utf-8")
                raise subprocess.CalledProcessError(1, command, output="generic failure")
            return subprocess.CompletedProcess(command, 0, stdout="")

        with patch.object(run_regiment, "require_gpu", return_value=(None, "cuda:0", "RTX 5070")), \
                patch.object(subprocess, "run", side_effect=execute):
            self.assertEqual(run_regiment.main(["--root", str(self.root), "--pilot", str(self.pilot)]), 1)
        run, = self.root.iterdir()
        self.assertEqual(json.loads((run / "report.json").read_text(encoding="utf-8")),
                         {"status": "failed", "error": "CUDA kernel failed"})


if __name__ == "__main__":
    unittest.main()
