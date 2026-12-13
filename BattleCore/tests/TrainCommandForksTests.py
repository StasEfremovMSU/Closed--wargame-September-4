import copy
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


TOOLS = Path(__file__).resolve().parents[1] / "tools"
sys.path.insert(0, str(TOOLS))
try:
    import train_command_forks as trainer
except ModuleNotFoundError as error:
    if error.name != "train_command_forks":
        raise
    trainer = None


def pair():
    outcome = {"team": 1, "start_living": 20, "end_living": 18,
               "routing_regiments": 0, "engaged_regiments": 1,
               "regiment_displacement_m": 20, "objective_approach_m": None}
    task = {"id": 71, "recipient": 3, "action": 1, "priority": 10,
            "intent": {"objective_position": [40, 0, 0], "objective_radius_m": 5}}
    baseline = {"candidate": {"source_task": 20, "tasks": [task], "order": None},
                "variant": "recorded", "state_hash": 14999139643165261861,
                "deliveries": [{"task": dict(task, id=171, created_tick=6), "root": True,
                                "delivery_status": 2, "received_tick": 7}],
                "follow_through": [{"parent_task": 171, "node": 3,
                                    "first_observed_tick": 7, "last_observed_tick": 18,
                                    "initial_pose": {"position": [0, 0, 0]},
                                    "last_observed_pose": {"position": [8, 0, 0]},
                                    "order": {"type": 1, "created_tick": 7, "delivery_tick": 7,
                                              "status": 1, "point": [40, 0, 0]},
                                    "displacement_m": 8, "has_route": True}],
                "outcomes": [outcome, dict(outcome, team=2)]}
    alternative = copy.deepcopy(baseline)
    alternative.update(variant="next_group_candidate", state_hash=10999139643165261861)
    alternative["candidate"]["tasks"][0]["action"] = 2
    alternative["deliveries"][0]["task"]["action"] = 2
    alternative["outcomes"][0]["end_living"] += 1
    return {"schema_version": 1, "battle_id": "scenario/1", "split_id": "scenario",
            "pair_id": "one", "scenario": "scenario", "seed": 1, "fork_tick": 5,
            "decision_tick": 6, "horizon_tick": 20, "team": 1, "node": 2, "level": "group",
            "observation": {"situation": {"observer": 2, "tick": 6, "contacts": [],
                                         "threats": [], "terrain": [],
                                         "own": {"living": 20, "initial": 30, "panic": False}},
                            "children": [], "profile": {"officer": 19, "aggression": .5},
                            "active_orders": []},
            "baseline": baseline, "alternative": alternative}


class CommandForksTrainingTests(unittest.TestCase):
    def setUp(self):
        self.assertIsNotNone(trainer, "command forks trainer is missing")
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = Path(directory.name)

    def report(self, *rows):
        sample = self.directory / "command-forks.jsonl"
        sample.write_text("\n".join(json.dumps(row) for row in rows), encoding="utf-8")
        result = subprocess.run([sys.executable, "-B", str(TOOLS / "train_command_forks.py"),
                                 "--dry-run", str(sample)], capture_output=True, text=True, check=True)
        return json.loads(result.stdout)

    def test_incomplete_fixture_reports_per_level_blockers_without_weight_output(self):
        report = self.report(pair())
        self.assertEqual(report["levels"]["group"]["effective_pairs"], 1)
        for level in ("army", "group", "regiment"):
            self.assertTrue(report["levels"][level]["blockers"])
        self.assertFalse(report["fit_performed"])
        self.assertEqual([path.name for path in self.directory.iterdir()], ["command-forks.jsonl"])

    def test_level_selection_is_reported_without_skipping_global_readiness(self):
        sample = self.directory / "command-forks.jsonl"
        sample.write_text(json.dumps(pair()), encoding="utf-8")
        result = subprocess.run([sys.executable, "-B", str(TOOLS / "train_command_forks.py"),
                                 "--dry-run", "--level", "regiment", str(sample)],
                                capture_output=True, text=True, check=True)
        report = json.loads(result.stdout)
        self.assertEqual(report["requested_levels"], ["regiment"])
        self.assertEqual(set(report["levels"]), {"army", "group", "regiment"})

    def test_level_selection_helper_defaults_to_every_rank(self):
        self.assertEqual(trainer.selected_levels(None), trainer.LEVELS)
        self.assertEqual(trainer.selected_levels(["regiment", "group"]), ("regiment", "group"))

    def test_level_selection_helper_rejects_malformed_and_duplicate_levels(self):
        for requested in (["magic"], ["regiment", "regiment"], []):
            with self.subTest(requested=requested), self.assertRaises(ValueError):
                trainer.selected_levels(requested)

    def test_same_scenario_across_seeds_and_sides_stays_in_one_split(self):
        example = pair()
        second = dict(example, battle_id="scenario/2", seed=2, team=2, pair_id="two",
                      node=3, observation=copy.deepcopy(example["observation"]))
        second["observation"]["situation"]["observer"] = 3
        report = self.report(example, second)
        self.assertEqual(report["levels"]["group"]["effective_pairs"], 2)
        self.assertEqual(report["levels"]["group"]["pairs_by_team"], {"1": 1, "2": 1})
        self.assertEqual([count for count in report["levels"]["group"]["pairs_by_split"].values()
                          if count], [2])

    def test_duplicate_interventions_and_undelivered_tasks_are_excluded(self):
        example = pair()
        duplicate = dict(example, pair_id="relabeled")
        undelivered = copy.deepcopy(example)
        undelivered.update(battle_id="scenario/2", seed=2, pair_id="two")
        undelivered["alternative"]["deliveries"] = []
        report = self.report(example, duplicate, undelivered)
        self.assertEqual(report["levels"]["group"]["effective_pairs"], 0)
        self.assertEqual(report["rejected"], {"duplicate": 2, "undelivered": 1})
        self.assertEqual(report["levels"]["group"]["rejected"], report["rejected"])

    def test_feature_vector_ignores_ids_and_post_decision_values(self):
        original = pair()
        changed = copy.deepcopy(original)
        changed.update(seed=999, team=2, node=17, decision_tick=9, battle_id="another", scenario="other")
        changed["observation"]["situation"].update(observer=17, tick=9, unknown_future_living=9)
        changed["observation"]["profile"]["officer"] = 333
        changed["baseline"]["candidate"].update(source_task=12)
        changed["baseline"]["candidate"]["tasks"][0]["id"] = 100
        changed["baseline"]["outcomes"][0]["end_living"] = 99
        features = trainer.candidate_features(original["observation"], original["baseline"]["candidate"])
        self.assertTrue(features)
        self.assertEqual(features, trainer.candidate_features(changed["observation"],
                                                              changed["baseline"]["candidate"]))
        self.assertNotEqual(features, trainer.candidate_features(original["observation"],
                                                                 original["alternative"]["candidate"]))

    def test_identity_state_is_ineffective_even_when_proposals_differ(self):
        example = pair()
        example["alternative"]["state_hash"] = example["baseline"]["state_hash"]
        self.assertEqual(self.report(example)["rejected"], {"ineffective": 1})

    def test_mismatched_start_and_ineligible_row_are_excluded(self):
        example = pair()
        example["alternative"]["outcomes"][0]["start_living"] += 1
        ineligible = dict(pair(), pair_id="two", seed=2, battle_id="scenario/2", eligible=False)
        self.assertEqual(self.report(example, ineligible)["rejected"], {"ineligible": 1, "invalid": 1})

    def test_delivery_of_prior_task_does_not_count_for_intervention(self):
        example = pair()
        example["alternative"]["deliveries"][0]["task"]["created_tick"] -= 1
        example["alternative"]["deliveries"][0]["task"]["action"] = 1
        self.assertEqual(self.report(example)["rejected"], {"undelivered": 1})

    def test_retained_assignment_with_observed_activation_counts_as_baseline(self):
        example = pair()
        example["baseline"]["deliveries"][0].update(received_tick=4)
        example["baseline"]["deliveries"][0]["task"]["created_tick"] = 3
        example["baseline"]["follow_through"][0]["order"].update(created_tick=4, delivery_tick=5)
        self.assertEqual(self.report(example)["levels"]["group"]["effective_pairs"], 1)

    def test_movement_away_from_order_point_and_route_failure_give_no_task_credit(self):
        example = pair()
        # Either case moving 8 m away should leave the utility tied when combat is identical.
        for branch in (example["baseline"], example["alternative"]):
            branch["outcomes"][0]["end_living"] = 18
        example["baseline"]["follow_through"][0].update(active_without_route=True, has_route=False)
        example["alternative"]["follow_through"][0].update(last_observed_pose={"position": [-8, 0, 0]})
        self.assertEqual(self.report(example)["rejected"], {"ineffective": 1})

    def test_matched_readiness_supersedes_headcounts_without_counting_panic_twice(self):
        example = pair()
        for branch in (example["baseline"], example["alternative"]):
            for outcome in branch["outcomes"]:
                outcome.update(start_readiness=.9, end_readiness=.8, routing_living=0)
        own = example["alternative"]["outcomes"][0]
        own.update(end_readiness=.4, routing_living=10, routing_regiments=1)
        self.assertAlmostEqual(trainer.matched_example(example).utility, -.16)
        own["routing_living"] = 0
        self.assertAlmostEqual(trainer.matched_example(example).utility, -.16)
        del own["end_readiness"]
        del own["start_readiness"]
        self.assertAlmostEqual(trainer.matched_example(example).utility, .02)

    def test_observed_objective_execution_supersedes_endpoint_progress(self):
        example = pair()
        example["alternative"]["outcomes"][0]["end_living"] = 18
        for branch, score in ((example["baseline"], 0.), (example["alternative"], .75)):
            branch["follow_through"][0]["objective_execution"] = score
        self.assertAlmostEqual(trainer.matched_example(example).utility, .1875)

    def test_legacy_movement_for_a_defense_assignment_does_not_count_as_holding(self):
        example = pair()
        for branch, action in ((example["baseline"], 0), (example["alternative"], 3)):
            branch["candidate"]["tasks"][0]["action"] = action
            branch["deliveries"][0]["task"]["action"] = action
            branch["outcomes"][0]["end_living"] = 18
        example["alternative"]["follow_through"][0].update(last_observed_pose={"position": [20, 0, 0]})
        self.assertEqual(self.report(example)["rejected"], {"ineffective": 1})

    def test_receipt_without_any_subordinate_follow_through_is_unusable(self):
        example = pair()
        for branch in (example["baseline"], example["alternative"]):
            branch["follow_through"] = []
        self.assertEqual(self.report(example)["rejected"], {"no_follow_through": 1})

    def test_pending_regiment_order_does_not_count_as_execution(self):
        example = dict(pair(), level="regiment")
        for branch, order_type in ((example["baseline"], 0), (example["alternative"], 1)):
            order = {"type": order_type, "point": [40, 0, 0], "created_tick": 6, "status": 0}
            branch["candidate"].update(order=dict(order), tasks=[])
            branch["deliveries"] = []
            branch["follow_through"][0]["order"] = order
        self.assertEqual(self.report(example)["rejected"], {"undelivered": 1})
        for branch in (example["baseline"], example["alternative"]):
            branch["follow_through"][0]["order"].update(status=1, delivery_tick=7)
        self.assertEqual(self.report(example)["levels"]["regiment"]["effective_pairs"], 1)

    def test_relabeling_battle_cannot_put_it_in_another_family(self):
        example = pair()
        relabeled = dict(example, scenario="new-name", split_id="new-family", pair_id="another")
        self.assertEqual(self.report(example, relabeled)["rejected"], {"inconsistent_family": 2})

    def test_related_scenario_starts_share_split_without_counting_as_duplicates(self):
        example = pair()
        second = dict(example, battle_id="scenario-variant/1", split_id="scenario-variant", pair_id="another")
        report = self.report(example, second)
        self.assertEqual(report["levels"]["group"]["effective_pairs"], 2)
        self.assertEqual(report["rejected"], {})

    def test_canonical_scenario_cannot_have_a_different_family_on_each_seed(self):
        example = pair()
        second = dict(example, scenario="new-name", seed=2, battle_id="scenario/2", pair_id="another")
        self.assertEqual(self.report(example, second)["rejected"], {"inconsistent_family": 2})

    def test_fit_request_on_unready_fixture_produces_no_artifact(self):
        self.report(pair())
        output = self.directory / "offline.json"
        result = subprocess.run([sys.executable, "-B", str(TOOLS / "train_command_forks.py"),
                                 "--fit", "--output", str(output), str(self.directory / "command-forks.jsonl")],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 2)
        self.assertFalse(output.exists())


if __name__ == "__main__":
    unittest.main()
