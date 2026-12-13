from contextlib import redirect_stderr
import csv
from io import StringIO
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
try:
    import train_regiment
except ModuleNotFoundError as error:
    if error.name != "train_regiment":
        raise
    train_regiment = None


FIELDS = ("split", "episode", "action", "baseline", "utility", "own_alive", "enemy_alive",
          "win", "f_context", "f_action")


def trials():
    return [
        ["train", 1, "keep", 1, 0, 3, 5, 0, 0, 2],
        ["train", 1, "advance", 0, 4, 4, 1, 1, 0, 6],
        ["val", 2, "keep", 1, 0, 3, 5, 0, 40, 100],
        ["val", 2, "advance", 0, 6, 4, 1, 1, 40, 200],
        ["test", 3, "keep", 1, 1, 4, 4, 0, 50, 100],
        ["test", 3, "advance", 0, 6, 6, 1, 1, 50, 200],
        ["test", 4, "keep", 1, 3, 5, 1, 1, 60, 100],
        ["test", 4, "advance", 0, 2, 4, 2, 1, 60, 200],
    ]


class RegimentTrainingTests(unittest.TestCase):
    def setUp(self):
        self.assertIsNotNone(train_regiment, "regiment trainer is missing")
        temporary = TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.directory = Path(temporary.name)
        self.source = self.directory / "trials.csv"

    def write_trials(self, rows, fields=FIELDS):
        with self.source.open("w", newline="", encoding="utf-8") as stream:
            writer = csv.writer(stream)
            writer.writerow(fields)
            writer.writerows(rows)

    def test_feature_order_and_episode_order_are_stable(self):
        self.write_trials(reversed(trials()))
        feature_names, splits = train_regiment.read_trials(self.source)
        self.assertEqual(feature_names, ("f_context", "f_action"))
        self.assertEqual([episode.number for episode in splits["test"]], [3, 4])

    def test_episode_cannot_cross_splits(self):
        rows = trials()
        rows[2][1] = 1
        self.write_trials(rows)
        with self.assertRaisesRegex(ValueError, "multiple splits"):
            train_regiment.read_trials(self.source)

    def test_all_splits_are_required(self):
        self.write_trials(trials()[:4])
        with self.assertRaisesRegex(ValueError, "no test episodes"):
            train_regiment.read_trials(self.source)

    def test_every_episode_needs_a_single_baseline(self):
        for invalid in [0, 2]:
            with self.subTest(baselines=invalid):
                rows = trials()
                rows[0][3], rows[1][3] = [invalid // 2] * 2
                self.write_trials(rows)
                with self.assertRaisesRegex(ValueError, "one baseline"):
                    train_regiment.read_trials(self.source)

    def test_duplicate_actions_are_rejected(self):
        rows = trials()
        rows[1][2] = "keep"
        self.write_trials(rows)
        with self.assertRaisesRegex(ValueError, "duplicate action"):
            train_regiment.read_trials(self.source)

    def test_empty_non_ascii_and_whitespace_actions_are_rejected(self):
        for action in ["", "café", " "]:
            with self.subTest(action=action):
                rows = trials()
                rows[1][2] = action
                self.write_trials(rows)
                with self.assertRaisesRegex(ValueError, "action"):
                    train_regiment.read_trials(self.source)

    def test_non_finite_data_and_invalid_flags_are_rejected(self):
        for column, value in [(3, 2), (4, "NaN"), (5, "-1"), (6, "Inf"), (7, "0.5"), (9, "Inf")]:
            with self.subTest(column=FIELDS[column], value=value):
                rows = trials()
                rows[1][column] = value
                self.write_trials(rows)
                with self.assertRaisesRegex(ValueError, FIELDS[column]):
                    train_regiment.read_trials(self.source)

    def test_incomplete_or_duplicate_csv_columns_are_rejected(self):
        for fields, rows in [(FIELDS, [trials()[0][:-1]]), ((*FIELDS[:-1], "f_context"), trials())]:
            with self.subTest(fields=fields, row_length=len(rows[0])):
                self.write_trials(rows, fields)
                with self.assertRaisesRegex(ValueError, "CSV"):
                    train_regiment.read_trials(self.source)

    def test_normalization_uses_training_features_and_handles_constants(self):
        self.write_trials(trials())
        _, splits = train_regiment.read_trials(self.source)
        self.assertEqual(train_regiment.normalization(splits["train"]), ((0.0, 4.0), (1.0, 2.0)))

    def test_relative_targets_compare_with_the_fsm_in_the_same_episode(self):
        rows = trials()
        rows[0][4] += 10
        rows[1][4] += 10
        self.write_trials(rows)
        _, splits = train_regiment.read_trials(self.source)
        self.assertEqual(train_regiment.training_pairs(splits["train"]), ([1], [0], [4.0], [1.0]))

    def test_heldout_report_pairs_choices_and_defaults_ties_to_fsm(self):
        self.write_trials(trials())
        _, splits = train_regiment.read_trials(self.source)
        evaluation, choices = train_regiment.evaluate(splits["test"], [4, 1, 2, 2])
        self.assertEqual(evaluation, {
            "count": 2, "gain": 2.5, "baseline_win": 0.5, "model_win": 1.0,
            "baseline_alive": 4.5, "model_alive": 5.5,
        })
        self.assertEqual(choices, [
            {"episode": 3, "baseline": "keep", "selected": "advance", "gain": 5.0},
            {"episode": 4, "baseline": "keep", "selected": "keep", "gain": 0.0},
        ])

    def test_atomic_json_preserves_prior_state_if_encoding_fails(self):
        target = self.directory / "report.json"
        train_regiment.write_json(target, {"status": "готово"})
        with self.assertRaises(ValueError):
            train_regiment.write_json(target, {"metric": float("nan")})
        self.assertEqual(json.loads(target.read_text(encoding="utf-8")), {"status": "готово"})
        self.assertEqual(list(self.directory.iterdir()), [target])

    def test_device_gate_rejects_other_gpus_without_starting_training(self):
        self.write_trials(trials())
        cuda = SimpleNamespace(is_available=lambda: True, device_count=lambda: 1,
                               get_device_name=lambda index: "NVIDIA GeForce RTX 5090")
        with patch.dict(sys.modules, torch=SimpleNamespace(cuda=cuda)), redirect_stderr(StringIO()):
            self.assertEqual(train_regiment.main(["--run", str(self.directory), "--epochs", "1",
                                                 "--seed", "42"]), 1)
        report = json.loads((self.directory / "report.json").read_text(encoding="utf-8"))
        self.assertEqual(report["status"], "failed")
        self.assertIn("RTX 5070", report["error"])
        self.assertEqual(report["episodes"], {"train": 1, "val": 1, "test": 2})
        self.assertFalse((self.directory / "candidate.json").exists())

    def test_preflight_selects_matching_visible_device_and_checks_kernel_result(self):
        names = ["NVIDIA GeForce RTX 5070 Ti", "NVIDIA GeForce RTX 5070",
                 "NVIDIA GeForce RTX 5080 Laptop GPU", "NVIDIA GeForce RTX 5080"]
        cuda = SimpleNamespace(is_available=lambda: True, device_count=lambda: len(names),
                               get_device_name=names.__getitem__, synchronize=lambda device: None)

        class Probe:
            value = 16.0

            def __matmul__(self, other):
                return self

            def __getitem__(self, key):
                return self

            def item(self):
                return self.value

        probe = Probe()
        torch = SimpleNamespace(cuda=cuda, device=lambda kind, index: f"{kind}:{index}",
                                float32="float32", ones=lambda *args, **kwargs: probe)
        with patch.dict(sys.modules, torch=torch):
            self.assertEqual(train_regiment.require_gpu()[1:], ("cuda:1", "NVIDIA GeForce RTX 5070"))
            self.assertEqual(train_regiment.require_gpu("5080")[1:],
                             ("cuda:3", "NVIDIA GeForce RTX 5080"))
            names.pop()
            with self.assertRaisesRegex(RuntimeError, r"requires CUDA.*RTX 5080"):
                train_regiment.require_gpu("5080")
            probe.value = 0.0
            with self.assertRaisesRegex(RuntimeError, "CUDA kernel check"):
                train_regiment.require_gpu()

    def test_explicit_5080_rejects_a_5070_in_standalone_trainer(self):
        self.write_trials(trials())
        cuda = SimpleNamespace(is_available=lambda: True, device_count=lambda: 1,
                               get_device_name=lambda index: "NVIDIA GeForce RTX 5070")
        with patch.dict(sys.modules, torch=SimpleNamespace(cuda=cuda)), redirect_stderr(StringIO()):
            self.assertEqual(train_regiment.main(["--run", str(self.directory), "--epochs", "1",
                                                 "--seed", "42", "--gpu", "5080"]), 1)
        report = json.loads((self.directory / "report.json").read_text(encoding="utf-8"))
        self.assertIn("requires CUDA on an NVIDIA GeForce RTX 5080", report["error"])
        self.assertFalse((self.directory / "candidate.json").exists())


if __name__ == "__main__":
    unittest.main()
