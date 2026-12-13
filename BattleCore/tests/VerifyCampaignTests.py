import importlib.util
import csv
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

TOOLS = Path(__file__).resolve().parents[1] / "tools"
sys.path.insert(0, str(TOOLS))
from train_campaign import Dataset, evaluate
from CampaignTrainingTests import write_field

MISSIONS = ("attack", "defend", "support", "withdraw", "reserve")
COLUMNS = """split episode action baseline utility own_alive enemy_alive win mission
mission_score combat preserve rout support speed penalty brigade army f_x f_decoy""".split()


@unittest.skipUnless(importlib.util.find_spec("numpy"), "NumPy is required for independent replay")
class VerifyCampaignTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.directory = Path(temporary.name)
        self.data = self.directory / "data"
        self.data.mkdir()
        self.run = self.directory / "run"
        self.run.mkdir()
        self.output = self.directory / "independent.json"
        for shard, enemy in (("0000", 4), ("0100", 6), ("0101", 5)):
            self.write_shard(shard, enemy)

        dataset = Dataset(self.data)
        dataset.refresh()
        self.report = {
            "status": "complete", "seed": 771, "steps_per_model": 8, "shards": 3,
            "episodes": {key: len(rows) for key, rows in dataset.splits.items()},
            "models": {},
        }
        for name in "ABCD":
            sign = -1 if name == "A" else 1
            self.write_model(name, sign)
            trial_scores = [sign, 0] * len(dataset.splits["test"])
            self.report["models"][name] = {
                "best_step": 7, "test": evaluate(dataset.splits["test"], trial_scores, name),
            }
        self.write_report()

    def write_shard(self, name, enemy):
        with (self.data / f"{name}.csv").open("w", newline="", encoding="utf-8") as file:
            writer = csv.writer(file)
            writer.writerow(COLUMNS)
            for number, (split, mission) in enumerate(
                [(split, "attack") for split in ("train", "val")]
                + [("test", mission) for mission in MISSIONS]
            ):
                writer.writerow((split, number, "z_fsm", 1, 0, 7, 7, 0, mission,
                                 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 10))
                writer.writerow((split, number, "a_attack", 0, 2, 8, enemy, 1, mission,
                                 1, .2, .4, .3, .5, .6, .1, .4, .7, 5, 6))

    def write_model(self, name, sign, features=("f_x", "f_decoy")):
        export = {
            "schema_version": 1, "seed": 771, "epoch": 7, "feature_names": features,
            "normalization": {"mean": [1, 10], "scale": [2, 4]},
            "layers": [
                {"weight": [[1, 1], [-1, -1]], "bias": [0, 1], "activation": "relu"},
                {"weight": [[sign, 0]], "bias": [0], "activation": "linear"},
            ],
        }
        (self.run / f"{name}.json").write_text(json.dumps(export), encoding="utf-8")

    def write_report(self):
        (self.run / "report.json").write_text(json.dumps(self.report), encoding="utf-8")

    def verify(self, *arguments):
        return subprocess.run(
            [sys.executable, "-B", str(TOOLS / "verify_campaign.py"),
             "--data", str(self.data), "--run", str(self.run), "--out", str(self.output), *arguments],
            capture_output=True, text=True, encoding="utf-8", check=False,
        )

    def result(self):
        return json.loads(self.output.read_text(encoding="utf-8"))

    def test_verifies_exports_and_reports_fsm_and_paired_model_gains(self):
        run = self.verify()
        self.assertEqual(run.returncode, 0, run.stderr)
        result = self.result()
        self.assertTrue(result["verified"])
        self.assertTrue(result["report_comparison"]["D"]["exact_match"])
        overall = result["overall"]
        self.assertEqual(overall["count"], 15)
        self.assertEqual(overall["models"]["FSM"]["actions"], {"z_fsm": 15})
        self.assertEqual(overall["models"]["A"]["actions"], {"z_fsm": 15})
        self.assertEqual(overall["models"]["D"]["actions"], {"a_attack": 15})
        against_fsm = overall["paired_vs_fsm"]["D"]
        self.assertAlmostEqual(against_fsm["d_gain"]["mean"], .475)
        self.assertEqual(against_fsm["enemy_alive_reduction"]["mean"], 2)
        self.assertEqual(against_fsm["own_survival_gain"]["mean"], 1)
        self.assertEqual(against_fsm["task_score_delta"]["mean"], 1)
        self.assertAlmostEqual(against_fsm["combat_effect_delta"]["mean"], .2)
        self.assertEqual(overall["paired_vs_a"]["C"], overall["paired_vs_fsm"]["C"])
        self.assertEqual(against_fsm["own_survival_gain"]["ci95"], [1, 1])
        low, high = against_fsm["enemy_alive_reduction"]["ci95"]
        self.assertLess(low, 2)
        self.assertGreater(high, 2)

    def test_attack_mission_and_continuation_shards_are_separate(self):
        run = self.verify("--continuation-start", "101")
        self.assertEqual(run.returncode, 0, run.stderr)
        result = self.result()
        self.assertEqual(set(result["missions"]), set(MISSIONS))
        self.assertEqual(result["missions"]["attack"]["count"], 3)
        self.assertEqual(result["missions"]["attack"]["models"]["D"]["fully_scored_rate"], 1)
        batches = result["label_batches"]
        self.assertEqual(batches["initial"]["count"], 10)
        self.assertEqual(batches["continuation"]["count"], 5)
        self.assertEqual(set(batches["continuation_shards"]), {"0101"})
        self.assertEqual(batches["continuation_shards"]["0101"]["paired_vs_fsm"]["D"]
                         ["enemy_alive_reduction"]["mean"], 2)

    def test_model_action_difference_fails_even_if_report_totals_are_finite(self):
        self.write_model("D", 0)
        run = self.verify()
        self.assertEqual(run.returncode, 1, run.stderr)
        result = self.result()
        self.assertFalse(result["verified"])
        mismatch = result["report_comparison"]["D"]["differences"]
        self.assertTrue(any(item["path"].startswith("actions.") for item in mismatch))

    def test_action_counts_require_exact_agreement(self):
        actions = self.report["models"]["D"]["test"]["actions"]
        actions["a_attack"] += 1e-13
        self.write_report()
        run = self.verify()
        self.assertEqual(run.returncode, 1, run.stderr)
        difference = self.result()["report_comparison"]["D"]["differences"][0]
        self.assertEqual(difference["path"], "actions.a_attack")
        self.assertFalse(difference["within_float_tolerance"])

    def test_small_float_delta_is_disclosed_without_claiming_exact_match(self):
        test = self.report["models"]["D"]["test"]
        test["d_gain"] += 1e-14
        self.write_report()
        run = self.verify()
        self.assertEqual(run.returncode, 0, run.stderr)
        model = self.result()["report_comparison"]["D"]
        self.assertFalse(model["exact_match"])
        self.assertEqual([item["path"] for item in model["differences"]], ["d_gain"])
        self.assertTrue(model["differences"][0]["within_float_tolerance"])

    def test_rejects_checkpoint_with_permuted_feature_names(self):
        self.write_model("B", 1, ("f_decoy", "f_x"))
        run = self.verify()
        self.assertEqual(run.returncode, 1, run.stderr)
        self.assertIn("feature", run.stderr.lower())

    def test_rejects_data_with_unconsumed_shard(self):
        self.write_shard("0102", 7)
        run = self.verify()
        self.assertEqual(run.returncode, 1, run.stderr)
        self.assertIn("shard", run.stderr.lower())

    def test_rejects_incomplete_report(self):
        self.report["status"] = "running"
        self.write_report()
        run = self.verify()
        self.assertEqual(run.returncode, 1, run.stderr)
        self.assertIn("complete", run.stderr.lower())

    def test_field_replay_checks_manifest_bytes_and_reports_continuations(self):
        from train_campaign import FieldDataset

        write_field(self.data / "initial", [(0, "train", False), (1, "val", False),
                                            (2, "test", False)])
        write_field(self.data / "later", [(3, "test", False)], "policy/a")
        dataset = FieldDataset(self.data, "regiment")
        dataset.refresh()
        self.report["provenance"] = dataset.provenance
        self.report["horizon_seconds"] = 10
        self.report["max_switches"] = None
        self.report["shards"] = 2
        self.report["episodes"] = {"train": 1, "val": 1, "test": 2}
        checkpoint = {
            "schema_version": 1, "seed": 771, "epoch": 7, "feature_names": ["f_x"],
            "normalization": {"mean": [0], "scale": [1]},
            "layers": [
                {"weight": [[1]], "bias": [0], "activation": "relu"},
                {"weight": [[1]], "bias": [0], "activation": "linear"},
            ],
        }
        for name in "ABCD":
            (self.run / f"{name}.json").write_text(json.dumps(checkpoint))
            self.report["models"][name]["test"] = evaluate(dataset.splits["test"], [2] * 4, name)
        self.write_report()
        run = self.verify()
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertEqual(self.result()["continuations"]["policy/a"]["count"], 1)
        self.assertEqual(self.result()["overall"]["models"]["D"]["task_success_rate"], 0)
        self.assertEqual((self.result()["horizon_seconds"], self.result()["max_switches"]), (10, None))
        self.report["horizon_seconds"] = 600
        self.write_report()
        run = self.verify()
        self.assertEqual(run.returncode, 1, run.stderr)
        self.assertIn("horizon", run.stderr.lower())
        self.report["horizon_seconds"] = 10
        self.write_report()
        manifest = self.data / "later" / "manifest.jsonl"
        manifest.write_text(manifest.read_text().replace('"source":', '"source" :'))
        run = self.verify()
        self.assertEqual(run.returncode, 1, run.stderr)
        self.assertIn("provenance", run.stderr.lower())


if __name__ == "__main__":
    unittest.main()
