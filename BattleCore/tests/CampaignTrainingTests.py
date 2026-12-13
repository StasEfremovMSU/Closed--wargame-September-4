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


if __name__ == "__main__":
    unittest.main()



