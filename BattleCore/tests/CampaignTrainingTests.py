from contextlib import redirect_stderr
import csv
from io import StringIO
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
try:
    import train_campaign
except ModuleNotFoundError as error:
    if error.name != "train_campaign":
        raise
    train_campaign = None


COLUMNS = """split episode action baseline utility own_alive enemy_alive win mission
mission_score combat preserve rout support speed penalty brigade army f_x""".split()


def write_shard(path, rows=None, feature=2):
    if rows is None:
        rows = [
            (split, episode, action, baseline, *values)
            for episode, split in enumerate(("train", "val", "test"))
            for action, baseline, values in (
                ("z_fsm", 1, (0, 7, 7, 0, "capture", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)),
                ("a_model", 0, (2, 8, 4, 1, "capture", 1, .2, .4, .3, .5, .6, .1, .4, .7, feature)),
            )
        ]
    with path.open("w", newline="", encoding="utf-8") as file:
        writer = csv.writer(file)
        writer.writerow(COLUMNS)
        writer.writerows(rows)


def write_field(path, starts, continuation="fsm", horizon=200, max_switches=None):
    path.mkdir()
    rows, entries = [], []
    for episode, (start, split, panic) in enumerate(starts):
        trial = (0, 7, 7, 0, "defend", .8, .2, .4, .3, .5, .6, .1, .4, .7, 2)
        rows.extend(((split, episode, "fsm", 1, *trial), (split, episode, "hold", 0, *trial)))
        entries.append({
            "schema_version": 1, "episode": episode, "split": split, "source": "generated_field",
            "scenario": "assault-defended-post", "scenario_seed": start, "start_id": f"field-v1/{start}",
            "role": "regiment", "assignment": "defend", "intervention": "regiment_execution_order",
            "actor_node": 1, "decision_tick": 40, "horizon_ticks": horizon,
            "continuation": continuation, "eligible": True, "panic": panic, "player_controlled": False,
            "branches": {"fsm": {"task_success": False}, "hold": {"task_success": True}},
        })
        if max_switches is not None:
            entries[-1]["max_switches"] = max_switches
    write_shard(path / "trials.csv", rows)
    (path / "manifest.jsonl").write_text("".join(json.dumps(entry) + "\n" for entry in entries))


class CampaignTrainingTests(unittest.TestCase):
    def setUp(self):
        self.assertIsNotNone(train_campaign, "campaign trainer is missing")
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = Path(directory.name)
        write_shard(self.directory / "0000.csv")

    def test_refresh_adds_training_with_local_ids_but_preserves_validation(self):
        dataset = train_campaign.Dataset(self.directory)
        self.assertTrue(dataset.refresh())
        write_shard(self.directory / "0001.csv.tmp")
        self.assertFalse(dataset.refresh())
        write_shard(self.directory / "0001.csv", feature=9)
        self.assertTrue(dataset.refresh())
        self.assertFalse(dataset.refresh())
        self.assertEqual(dataset.features, ("f_x",))
        self.assertEqual(len(dataset.splits["val"]), 1)
        self.assertEqual(dataset.splits["val"][0].trials[0].features, (2.0,))
        self.assertEqual(len(dataset.splits["test"]), 2)
        self.assertEqual({episode.number for episode in dataset.splits["train"]}, {
            ("0000", 0), ("0001", 0),
        })

    def test_pairs_subtract_fsm_for_each_reward(self):
        dataset = train_campaign.Dataset(self.directory)
        dataset.refresh()
        reference, alternative, gains, weights = train_campaign.training_pairs(dataset.splits["train"])
        self.assertEqual((reference, alternative, weights), ([1], [0], [1.0]))
        self.assertEqual(gains[0][0], 2.0)
        self.assertAlmostEqual(gains[0][3], .475)

    def test_hierarchy_uses_different_weights_at_each_level(self):
        for role, expected in (("regiment", .375), ("group", .505), ("general", .5075)):
            with self.subTest(role=role):
                self.assertAlmostEqual(train_campaign.hierarchy_reward(role, .25, .6, .5),
                                       expected)

    def test_equal_scores_keep_fsm_and_metrics_capture_the_alternative(self):
        dataset = train_campaign.Dataset(self.directory)
        dataset.refresh()
        episodes = dataset.splits["test"]
        tied = train_campaign.evaluate(episodes, [1.0, 1.0], "A")
        self.assertEqual(tied["actions"], {"z_fsm": 1})
        self.assertEqual(tied["d_gain"], 0.0)
        selected = train_campaign.evaluate(episodes, [2.0, 1.0], "A")
        self.assertAlmostEqual(selected["d_gain"], .475)
        self.assertEqual(selected["objective_gain"], 2.0)
        self.assertEqual(selected["fully_scored_rate"], 1.0)
        self.assertEqual(selected["enemy_alive"], 4.0)
        self.assertEqual(selected["enemy_alive_reduction"], 3.0)
        self.assertEqual(selected["penalty_total"], .1)

    def test_validation_prefers_common_d_gain_when_objective_gain_disagrees(self):
        legacy_choice = {"d_gain": -.01, "objective_gain": 2.0}
        mission_choice = {"d_gain": .03, "objective_gain": -.25}
        self.assertTrue(train_campaign.improves_validation(mission_choice, legacy_choice))
        self.assertFalse(train_campaign.improves_validation(legacy_choice, mission_choice))
        self.assertFalse(train_campaign.improves_validation(mission_choice, mission_choice))

    def test_episode_cannot_cross_splits_even_with_different_action_names(self):
        write_shard(self.directory / "0001.csv", [
            ("train", 0, "a", 0, 2, 8, 4, 1, "capture", 1, .2, .4, .3, .5, .6, .1, .4, .7, 2),
            ("val", 0, "z", 1, 0, 7, 7, 0, "capture", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0),
        ])
        dataset = train_campaign.Dataset(self.directory)
        with self.assertRaisesRegex(ValueError, "multiple splits"):
            dataset.refresh()

    def test_records_default_budget_and_simulator_configuration(self):
        run = self.directory / "run"
        # An empty dataset makes the CLI stop before reaching GPU training.
        empty = self.directory / "empty"
        empty.mkdir()
        with redirect_stderr(StringIO()):
            self.assertEqual(train_campaign.main(["--data", str(empty), "--run", str(run)]), 1)
        report = json.loads((run / "report.json").read_text(encoding="utf-8"))
        self.assertEqual((report["budget_seconds"], report["horizon_seconds"], report["max_switches"]),
                         (3600, 600, 30))

    def test_field_dry_run_counts_all_validation_and_excludes_panicked_forks(self):
        data, run = self.directory / "field", self.directory / "run"
        data.mkdir()
        write_field(data / "initial", [(0, "train", False), (1, "val", False),
                                      (2, "test", False), (3, "train", True)], horizon=800, max_switches=4)
        write_field(data / "later", [(n, "val", False) for n in range(10, 211)], "policy/a",
                    horizon=800, max_switches=4)
        self.assertEqual(train_campaign.main(["--data", str(data), "--run", str(run),
                                             "--field", "--dry-run"]), 0)
        report = json.loads((run / "report.json").read_text())
        self.assertEqual(report["status"], "dry_run")
        self.assertEqual(report["episodes"], {"train": 1, "val": 202, "test": 1})
        self.assertEqual((report["horizon_seconds"], report["max_switches"]), (40, 4))
        self.assertEqual(set(report["provenance"]["shards"]), {"initial", "later"})
        self.assertEqual(list(run.iterdir()), [run / "report.json"])

    def test_cannot_reuse_a_battle_in_test_with_a_different_continuation(self):
        data = self.directory / "field"
        data.mkdir()
        write_field(data / "input1", [(7, "train", False)])
        write_field(data / "input2", [(7, "test", False)], "policy/a")
        errors = StringIO()
        with redirect_stderr(errors):
            status = train_campaign.main(["--data", str(data), "--run", str(self.directory / "run"),
                                          "--field", "--dry-run"])
        self.assertEqual(status, 1)
        self.assertIn("multiple splits", errors.getvalue())

    def test_field_scores_task_success_from_branch_and_keeps_continuations_separate(self):
        data = self.directory / "field"
        write_field(data, [(0, "test", False)])
        dataset = getattr(train_campaign, "FieldDataset", None)
        self.assertIsNotNone(dataset, "field ingestion is missing")
        dataset = dataset(data, "regiment")
        dataset.refresh()
        metrics = train_campaign.evaluate(dataset.splits["test"], [0., 1.], "C")
        self.assertEqual(metrics["task_success_rate"], 1.)
        self.assertEqual(metrics["baseline_task_success_rate"], 0.)
        self.assertEqual(metrics["continuations"]["fsm"]["missions"]["defend"]["task_success_rate"], 1.)
        self.assertNotIn("fully_scored_rate", metrics)

    def test_field_batches_with_different_horizons_are_rejected(self):
        data = self.directory / "field"
        data.mkdir()
        write_field(data / "one", [(1, "train", False)])
        write_field(data / "two", [(2, "test", False)], horizon=800)
        dataset_type = getattr(train_campaign, "FieldDataset")
        with self.assertRaisesRegex(ValueError, "horizon"):
            dataset_type(data, "regiment").refresh()

    def test_field_fit_needs_explicit_fit_flag(self):
        args = ["--data", str(self.directory), "--run", str(self.directory / "run"), "--field"]
        with redirect_stderr(StringIO()) as errors:
            with self.assertRaises(SystemExit) as result:
                train_campaign.main(args)
        self.assertEqual(result.exception.code, 2)
        self.assertIn("--fit", errors.getvalue())


if __name__ == "__main__":
    unittest.main()



