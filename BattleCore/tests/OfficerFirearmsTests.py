"""Check the launch contract with a small native collection and no weight fitting."""
import csv
import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import run_officer_firearms as runner

TRAINER = runner.BUILD / "Release/battle_officer_training.exe"


class FirearmsTest(unittest.TestCase):
    def test_check_does_not_start_training(self):
        with patch.object(runner, "prepare", return_value=(None, None, None, None)), \
             patch.object(runner, "train") as train:
            runner.main(["--check"])
            train.assert_not_called()

    def test_catalog_matches_game_and_eras_have_equal_training_starts(self):
        rows = runner.load_profile(TRAINER)
        self.assertEqual(len(rows), 11)
        self.assertEqual({row["era"] for row in rows}, {"great_northern_war", "napoleonic"})
        for row in rows:
            northern = row["era"] == "great_northern_war"
            self.assertEqual(row["linear_infantry"], "0" if northern else "1")
            self.assertAlmostEqual(float(row["panic_fraction"]), 0.52 if northern else 0.5)
        for split, expected in (("train", 7), ("validation", 2), ("holdout", 2)):
            self.assertEqual(sum(r["split"] == split for r in rows), expected)

    def test_playable_exercises_do_not_change_the_historical_profile(self):
        with tempfile.TemporaryDirectory() as tmp:
            content = Path(tmp)
            presets = content / "HistoricalPresets"
            shutil.copytree(runner.CONTENT / "HistoricalPresets", presets)
            shutil.copytree(runner.CONTENT / "eras", content / "eras")
            exercise_file = presets / "B04051C238784B79A4845C248086264C.json"
            exercise = json.loads(exercise_file.read_bytes())
            exercise_file.unlink()
            with patch.object(runner, "CONTENT", content):
                historical = runner.load_profile(TRAINER)
                for terrain in ("Waterloo", "ExerciseTerrain"):
                    with self.subTest(terrain=terrain):
                        exercise_file.write_text(json.dumps(dict(exercise, terrain=terrain, playable_exercise=True)))
                        self.assertEqual(runner.load_profile(TRAINER), historical)
                exercise_file.write_text(json.dumps(dict(exercise, playable_exercise=False)))
                with self.assertRaises(subprocess.CalledProcessError):
                    runner.load_profile(TRAINER)

    def test_all_collection_maps_supply_rows_and_blocks_preserve_calibration(self):
        profile = runner.load_profile(TRAINER)
        with tempfile.TemporaryDirectory() as tmp:
            seeds = []
            for block in (0, 1):
                output = Path(tmp) / str(block)
                args = [TRAINER, "collect-firearms-v3", output, "2", "4"]
                if block:
                    args.append(f"--seed-block={block}")
                subprocess.run([*args, runner.CONTENT / "HistoricalPresets"], check=True)
                path = output / "rollouts.csv"
                runner.check_rollouts(path, profile)
                with path.open(newline="") as stream:
                    seeds.append({(r["split"], r["family"], r["seed"]) for r in csv.DictReader(stream)})
            for split in ("train", "validation"):
                old, new = ({key for key in group if key[0] == split} for group in seeds)
                self.assertTrue(old and new)
                if split == "train":
                    self.assertTrue(old.isdisjoint(new))
                else:
                    self.assertEqual(old, new)

    def test_foreign_map_and_wrong_split_rejected_before_fit(self):
        profile = [{"family": "Poltava", "split": "train"}, {"family": "Marengo", "split": "validation"}]
        with tempfile.TemporaryDirectory() as root:
            data = Path(root) / "rollouts.csv"
            for bad in ["Hastings,train", "Marengo,train"]:
                data.write_text("family,split\nPoltava,train\nMarengo,validation\n" + bad)
                with self.assertRaises(ValueError):
                    runner.check_rollouts(data, profile)

    def test_better_total_cannot_hide_a_map_regression(self):
        def report(policy, counts):
            def totals(count):
                return {"totals": {"mission_success": count, "blue_lost": 1, "early_order_changes": 1}}
            return {policy: totals(sum(counts)), "families": {
                name: {policy: totals(count)} for name, count in zip(("Marengo", "Kliszow"), counts)}}
        checks = runner.promotion_checks(report("trained", (8, 1)), report("fsm", (3, 2)), "fsm")
        self.assertTrue(checks["more_completed_tasks"])
        self.assertFalse(checks["no_map_regression"])

    def test_rejects_first_firearms_candidate_inferior_to_deployed_napoleonic(self):
        def total(success):
            return {"totals": {"mission_success": success, "blue_lost": 1, "early_order_changes": 1}}

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            policies = root / "GroupPolicies"
            policies.mkdir()
            (policies / "NapoleonicV3.bmlp").write_text("original")
            candidate = root / runner.MODEL
            candidate.write_text("candidate")
            rows = [
                {"family": name, "era": era, "split": split}
                for split in ("validation", "holdout")
                for name, era in (("France", "napoleonic"), ("Russia", "great_northern_war"))
            ]

            def evaluate(binary, python, weights, folder, mode, split, profile):
                learned = total(3 if weights.name == candidate.name else 4)
                families = {r["family"]: {"trained": learned, "held": total(2), "fsm": total(1)}
                            for r in profile if r["split"] == split}
                return {"families": families, "starts": sorted((name, "1") for name in families),
                        "model_sha256": runner.digest(weights)}

            assess = getattr(runner, "assess_candidate", None)
            self.assertIsNotNone(assess, "deployed-policy evaluation is missing")
            with patch.object(runner, "CONTENT", root), patch.object(runner, "evaluate", side_effect=evaluate):
                checks = assess("binary", "python", candidate, root, rows)
            self.assertFalse(checks["passed"])
            for split in ("validation", "holdout"):
                self.assertFalse(checks["splits"][split]["napoleonic"]["deployed"]["no_map_regression"])
                self.assertTrue(checks["splits"][split]["great_northern_war"]["deployed"]["more_completed_tasks"])
            self.assertFalse((policies / runner.MODEL).exists())

    def test_successful_training_is_evaluation_only_by_default(self):
        rows = [{"family": "Poltava", "split": "train"}]
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            policies = root / "GroupPolicies"
            policies.mkdir()

            def run(args, check):
                if args[1] == "collect-firearms-v3":
                    (args[2] / "rollouts.csv").write_text("family,split\nPoltava,train\n")
                elif args[2] == "fit":
                    (args[3] / "group-policy-v3.txt").write_text("candidate")

            with patch.object(runner, "OUT", root), patch.object(runner, "CONTENT", root), \
                 patch.object(runner.subprocess, "run", side_effect=run), \
                 patch.object(runner, "assess_candidate", return_value={"passed": True}, create=True):
                runner.train("binary", "python", "cpu", rows)
            self.assertFalse((policies / runner.MODEL).exists())
            self.assertEqual((next(root.glob("FirearmsV3-*")) / runner.MODEL).read_text(), "candidate")


if __name__ == "__main__":
    if len(sys.argv) > 1:
        TRAINER = Path(sys.argv.pop(1))
    unittest.main()
