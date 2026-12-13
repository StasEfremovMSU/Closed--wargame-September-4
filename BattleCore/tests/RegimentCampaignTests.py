import csv
import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


EXECUTABLE = Path(sys.argv.pop(1))
LEGACY_LIMITS = ["--horizon-seconds", "180", "--max-switches", "6"]
ACTIONS = {"fsm", "hold", "attack", "flank", "withdraw"}
MISSIONS = {"attack", "defend", "support", "withdraw", "reserve"}
METRICS = {"mission_score", "combat", "preserve", "rout", "support", "speed",
           "penalty", "brigade", "army"}


def write_policy(policy, header, action="hold"):
    names = [name for name in header if name.startswith("f_")]
    size = len(names)
    policy.write_text(json.dumps({
        "schema_version": 1, "seed": 45, "epoch": 1, "feature_names": names,
        "normalization": {"mean": [0] * size, "scale": [1] * size},
        "layers": [
            {"weight": [[int(name == f"f_action_{action}") for name in names]],
             "bias": [0], "activation": "relu"},
            {"weight": [[1]], "bias": [0], "activation": "linear"},
        ],
    }))


class RegimentCampaignTests(unittest.TestCase):
    def test_field_duel_reverses_execution_policy_on_each_fixed_start(self):
        with tempfile.TemporaryDirectory() as temporary:
            scratch = Path(temporary)
            trials = scratch / "feature-schema"
            subprocess.run([EXECUTABLE, "--out", trials, "--episodes", "1", "--seed", "45",
                            "--horizon-seconds", "1"], check=True)
            policy = scratch / "hold.json"
            with (trials / "trials.csv").open(newline="") as rows:
                write_policy(policy, next(csv.reader(rows)))
            weights = policy.read_bytes()
            output = scratch / "duels"
            result = subprocess.run([EXECUTABLE, "--out", output, "--episodes", "7", "--seed", "45",
                                     "--field-duel", policy, "fsm", "--horizon-seconds", "45",
                                     "--max-switches", "3"], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(policy.read_bytes(), weights)
            rows = [json.loads(line) for line in (output / "field-duels.jsonl").read_text().splitlines()]

        self.assertEqual([(row["episode"], row["orientation"]) for row in rows],
                         [(episode, orientation) for episode in range(7) for orientation in (0, 1)])
        self.assertEqual(len({row["scenario_seed"] for row in rows}), 7)
        policy_ids = set()
        for first, second in zip(rows[::2], rows[1::2]):
            for key in ("scenario_seed", "start_hash", "defender", "start_tick", "start_alive", "missions",
                        "decision_start_tick", "decision_start_hash"):
                self.assertEqual(first[key], second[key])
            for orientation, row in enumerate((first, second)):
                sides = row["sides"]
                policy_side, fsm_side = sides[orientation], sides[1 - orientation]
                policy_ids.add(policy_side["policy"])
                self.assertEqual(fsm_side["policy"], "fsm")
                self.assertEqual(fsm_side["selected_alternatives"], 0)
                self.assertEqual(fsm_side["applied"], 0)
                self.assertLessEqual(policy_side["applied"], policy_side["submitted"])
                self.assertLessEqual(policy_side["submitted"], 3)
                self.assertLessEqual(policy_side["submitted"], policy_side["selected_alternatives"])
                self.assertTrue(all(1 + 4 * orientation <= decision["regiment"] <= 4 + 4 * orientation
                                    for decision in policy_side["decisions"]))
                self.assertLessEqual(row["elapsed_ticks"], 900)
                if row["outcome"] == "timeout":
                    self.assertEqual(row["elapsed_ticks"], 900)
                for side, initial in zip(sides, row["start_alive"]):
                    self.assertEqual(side["losses"], initial - side["alive"])
                    self.assertGreater(side["live_parent_commanders"], 0)
        self.assertEqual(len(policy_ids), 1)
        self.assertNotIn("fsm", policy_ids)
        for orientation in (0, 1):
            self.assertTrue(any(row["sides"][orientation]["applied"] > 0
                                for row in rows if row["orientation"] == orientation))
        self.assertTrue(any(first["end_hash"] != second["end_hash"]
                            for first, second in zip(rows[::2], rows[1::2])))

    def test_field_duel_reports_withdraw_destination_rewrite_separately_from_activation(self):
        with tempfile.TemporaryDirectory() as temporary:
            scratch = Path(temporary)
            trials = scratch / "feature-schema"
            subprocess.run([EXECUTABLE, "--out", trials, "--episodes", "1", "--seed", "4",
                            "--horizon-seconds", "1"], check=True)
            policy = scratch / "withdraw.json"
            with (trials / "trials.csv").open(newline="") as rows:
                write_policy(policy, next(csv.reader(rows)), action="withdraw")
            output = scratch / "duels"
            subprocess.run([EXECUTABLE, "--out", output, "--episodes", "1", "--seed", "4",
                            "--field-duel", policy, "fsm", "--horizon-seconds", "45",
                            "--max-switches", "3"], check=True)
            rows = [json.loads(line) for line in (output / "field-duels.jsonl").read_text().splitlines()]

        self.assertEqual(rows[0]["scenario"], "cover-withdrawal")
        side = rows[0]["sides"][0]
        activated = [decision for decision in side["decisions"] if decision["applied_next_tick"]]
        self.assertTrue(activated)
        self.assertIn("destination_mismatches", side)
        self.assertEqual(side["applied"], len(activated))
        for decision in activated:
            self.assertEqual(decision["action"], "withdraw")
            self.assertEqual(decision["observed_order_type"], "withdraw")
            self.assertNotEqual(decision["destination"], decision["observed_point"][:2])
            self.assertTrue(decision["destination_mismatch"])
        for row in rows:
            for side in row["sides"]:
                self.assertEqual(side["destination_mismatches"],
                                 sum(decision["destination_mismatch"] is True for decision in side["decisions"]))

    def test_field_duel_observes_objective_and_losses_without_resolving_timeout(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            subprocess.run([EXECUTABLE, "--out", output, "--episodes", "2", "--seed", "45",
                            "--field-duel", "fsm", "fsm", "--horizon-seconds", "600"], check=True)
            rows = [json.loads(line) for line in (output / "field-duels.jsonl").read_text().splitlines()]

        self.assertTrue(any(row["outcome"] == "timeout" for row in rows))
        self.assertTrue(any(sum(side["losses"] for side in row["sides"]) for row in rows))
        for row in rows:
            self.assertIn("objective_control", row)
        self.assertTrue(any(sum(row["objective_control"]["exclusive_seconds"]) for row in rows))
        for first, second in zip(rows[::2], rows[1::2]):
            self.assertEqual(first["end_hash"], second["end_hash"])
            self.assertEqual(first["objective_control"], second["objective_control"])
            self.assertEqual(first["last_loss_observed_tick"], second["last_loss_observed_tick"])
        for row in rows:
            control = row["objective_control"]
            expected_samples = (row["elapsed_ticks"] - row["decision_start_tick"]) // 20
            self.assertEqual(control["samples"], expected_samples)
            self.assertEqual(sum(control["exclusive_seconds"]) + control["contested_seconds"]
                             + control["unoccupied_seconds"], expected_samples)
            last_loss = row["last_loss_observed_tick"]
            if sum(side["losses"] for side in row["sides"]):
                self.assertIn(last_loss, range(1, row["elapsed_ticks"] + 1))
            else:
                self.assertIsNone(last_loss)
            if row["outcome"] == "timeout":
                self.assertEqual(row["winner"], -1)

    def test_experimental_flags_independently_enable_duel_resolution(self):
        flags = ("--bounded-field", "--recover-attack", "--rout-victory")
        with tempfile.TemporaryDirectory() as temporary:
            scratch = Path(temporary)
            options = ["--episodes", "1", "--seed", "45", "--duel", "fsm", "fsm",
                       "--max-switches", "0", "--horizon-seconds", "180"]
            for flag in flags:
                with self.subTest(flag=flag):
                    output = scratch / flag.removeprefix("--")
                    result = subprocess.run([EXECUTABLE, "--out", output, *options, "--checkpoints", flag],
                                            capture_output=True, text=True)
                    self.assertEqual(result.returncode, 0, result.stderr)
                    with (output / "resolution.csv").open(newline="") as records:
                        reader = csv.DictReader(records)
                        self.assertEqual(reader.fieldnames, ["episode", "mission", "elapsed_seconds", "outcome",
                                                              "winner", "reason", "recoveries"])
                        resolution, = reader
                    with (output / "checkpoints.csv").open(newline="") as records:
                        checkpoint, = csv.DictReader(records)
                    for field in ("episode", "mission", "outcome", "winner"):
                        self.assertEqual(resolution[field], checkpoint[field])
                    self.assertGreater(float(resolution["elapsed_seconds"]), 0)
                    self.assertLessEqual(float(resolution["elapsed_seconds"]), 180)
                    reasons = {"timeout": {"timeout"}, "victory": {"elimination", "rout"},
                               "draw": {"draw", "double_rout"}}
                    self.assertIn(resolution["reason"], reasons[resolution["outcome"]])
                    self.assertGreaterEqual(int(resolution["recoveries"]), 0)
                    if flag != "--recover-attack":
                        self.assertEqual(resolution["recoveries"], "0")

    def test_duel_checkpoints_match_shorter_runs(self):
        with tempfile.TemporaryDirectory() as temporary:
            scratch = Path(temporary)
            options = ["--episodes", "1", "--seed", "45", "--duel", "fsm", "fsm", "--max-switches", "0"]
            full = scratch / "full"
            result = subprocess.run([EXECUTABLE, "--out", full, *options, "--horizon-seconds", "900",
                                     "--checkpoints"], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            with (full / "checkpoints.csv").open(newline="") as records:
                reader = csv.DictReader(records)
                columns = ["episode", "mission", "seconds", "winner", "outcome",
                           "left_alive", "right_alive", "left_switches", "right_switches"]
                self.assertEqual(reader.fieldnames, columns)
                checkpoints = list(reader)
            self.assertEqual([row["seconds"] for row in checkpoints], ["180", "300", "600", "900"])
            for checkpoint in checkpoints:
                seconds = checkpoint.pop("seconds")
                short = scratch / seconds
                subprocess.run([EXECUTABLE, "--out", short, *options, "--horizon-seconds", seconds], check=True)
                self.assertEqual({entry.name for entry in short.iterdir()}, {"duels.csv"})
                with (short / "duels.csv").open(newline="") as records:
                    summary = next(csv.DictReader(records))
                self.assertEqual(checkpoint, {name: summary[name] for name in checkpoint})
                self.assertEqual((checkpoint["left_switches"], checkpoint["right_switches"]), ("0", "0"))
            self.assertEqual((full / "duels.csv").read_bytes(), (scratch / "900" / "duels.csv").read_bytes())

    def test_checkpoints_require_a_duel(self):
        with tempfile.TemporaryDirectory() as temporary:
            scratch = Path(temporary)
            result = subprocess.run([EXECUTABLE, "--out", scratch, "--episodes", "1", "--seed", "45",
                                     "--checkpoints"], capture_output=True, text=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("--checkpoints requires --duel", result.stderr)
            self.assertEqual(list(scratch.iterdir()), [])

    def test_activity_adds_interval_diagnostics_without_changing_duel_outputs(self):
        with tempfile.TemporaryDirectory() as temporary:
            scratch = Path(temporary)
            options = ["--episodes", "1", "--seed", "45", "--duel", "fsm", "fsm", "--max-switches", "0",
                       "--horizon-seconds", "900", "--checkpoints"]
            plain = scratch / "plain"
            diagnostic = scratch / "diagnostic"
            subprocess.run([EXECUTABLE, "--out", plain, *options], check=True)
            result = subprocess.run([EXECUTABLE, "--out", diagnostic, *options, "--activity"],
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual({entry.name for entry in plain.iterdir()}, {"duels.csv", "checkpoints.csv"})
            for name in ("duels.csv", "checkpoints.csv"):
                self.assertEqual((diagnostic / name).read_bytes(), (plain / name).read_bytes())
            with (diagnostic / "activity.csv").open(newline="") as records:
                activity = list(csv.DictReader(records))
            with (plain / "checkpoints.csv").open(newline="") as records:
                checkpoints = list(csv.DictReader(records))

        self.assertEqual([row["seconds"] for row in activity], ["180", "300", "600", "900"])
        self.assertTrue(any(int(row["left_panicking_alive"]) or int(row["right_panicking_alive"])
                            for row in activity))
        self.assertTrue(any(int(row["left_regiments_with_direct_enemy"]) or
                            int(row["right_regiments_with_direct_enemy"]) for row in activity))
        last_seconds = 0
        last_attack, last_death = "", ""
        previous_alive = None
        total_attacks, total_hits, total_deaths = 0, 0, 0
        for row, checkpoint in zip(activity, checkpoints):
            for field in ("episode", "mission", "seconds", "left_alive", "right_alive"):
                self.assertEqual(row[field], checkpoint[field])
            seconds = int(row["seconds"])
            for side in ("left", "right"):
                self.assertLessEqual(0, int(row[f"{side}_panicking_alive"]))
                self.assertLessEqual(int(row[f"{side}_panicking_alive"]), int(row[f"{side}_alive"]))
                self.assertIn(int(row[f"{side}_regiments_with_direct_enemy"]), range(4))
            for count, stamp, prior in (("attacks_launched", "last_attack_seconds", last_attack),
                                        ("deaths", "last_death_seconds", last_death)):
                if int(row[count]):
                    self.assertLessEqual(last_seconds, float(row[stamp]))
                    self.assertLess(float(row[stamp]), seconds)
                else:
                    self.assertEqual(row[stamp], prior)
            alive = int(row["left_alive"]) + int(row["right_alive"])
            if int(row["left_alive"]) and int(row["right_alive"]):
                gap = float(row["nearest_opposition_m"])
                self.assertTrue(math.isfinite(gap) and gap >= 0)
            else:
                self.assertEqual(row["nearest_opposition_m"], "")
            if previous_alive is not None:
                self.assertEqual(int(row["deaths"]), previous_alive - alive)
            total_attacks += int(row["attacks_launched"])
            total_hits += int(row["hits"])
            total_deaths += int(row["deaths"])
            last_attack, last_death = row["last_attack_seconds"], row["last_death_seconds"]
            last_seconds, previous_alive = seconds, alive
        self.assertGreater(total_attacks, 0)
        self.assertGreater(total_hits, 0)
        self.assertGreater(total_deaths, 0)

    def test_activity_requires_duel_checkpoints(self):
        with tempfile.TemporaryDirectory() as temporary:
            scratch = Path(temporary)
            options = ["--out", scratch, "--episodes", "1", "--seed", "45", "--activity"]
            for mode in ([], ["--duel", "fsm", "fsm"]):
                result = subprocess.run([EXECUTABLE, *options, *mode], capture_output=True, text=True)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("--activity requires --duel and --checkpoints", result.stderr)
                self.assertEqual(list(scratch.iterdir()), [])

    def test_activity_regiment_rows_match_running_checkpoint_totals(self):
        with tempfile.TemporaryDirectory() as temporary:
            scratch = Path(temporary)
            result = subprocess.run([EXECUTABLE, "--out", scratch, "--episodes", "3", "--seed", "45",
                                     "--duel", "fsm", "fsm", "--max-switches", "0", "--horizon-seconds", "600",
                                     "--checkpoints", "--activity"], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual({entry.name for entry in scratch.iterdir()},
                             {"duels.csv", "checkpoints.csv", "activity.csv", "regiments.csv"})
            with (scratch / "regiments.csv").open(newline="") as records:
                reader = csv.DictReader(records)
                self.assertEqual(reader.fieldnames,
                                 ["episode", "mission", "seconds", "side", "role", "regiment_id", "alive", "panic",
                                  "has_commander", "direct_enemy_count", "fsm_state", "assignment_type",
                                  "regiment_order", "regiment_order_status", "ai_action", "melee_engaged",
                                  "ranged_alive", "ranged_with_ammo"])
                regiments = list(reader)
            with (scratch / "activity.csv").open(newline="") as records:
                totals = list(csv.DictReader(records))
            with (scratch / "checkpoints.csv").open(newline="") as records:
                checkpoints = list(csv.DictReader(records))

        def checkpoint_key(row):
            return row["episode"], row["mission"], row["seconds"]

        self.assertTrue(regiments)
        running = {checkpoint_key(row) for row in checkpoints if row["outcome"] == "timeout"}
        self.assertEqual({checkpoint_key(row) for row in regiments}, running)
        ids = {(*checkpoint_key(row), row["regiment_id"]) for row in regiments}
        self.assertEqual(len(ids), len(regiments))
        self.assertEqual({row["role"] for row in regiments}, {"pilot", "partner", "outside"})
        self.assertEqual({row["side"] for row in regiments}, {"left", "right"})
        self.assertTrue(any(row["assignment_type"] != "none" for row in regiments))
        self.assertTrue(any(row["regiment_order"] != "none" for row in regiments))
        self.assertTrue(any(int(row["ranged_with_ammo"]) for row in regiments))
        for row in regiments:
            self.assertGreater(int(row["alive"]), 0)
            for flag in ("panic", "has_commander", "melee_engaged"):
                self.assertIn(row[flag], {"0", "1"})
            self.assertIn(int(row["direct_enemy_count"]), range(4))
            self.assertTrue(row["fsm_state"].isalpha())
            self.assertEqual(row["regiment_order"] == "none", row["regiment_order_status"] == "none")
            self.assertLessEqual(0, int(row["ranged_with_ammo"]))
            self.assertLessEqual(int(row["ranged_with_ammo"]), int(row["ranged_alive"]))
            self.assertLessEqual(int(row["ranged_alive"]), int(row["alive"]))
        for total in totals:
            if checkpoint_key(total) not in running:
                continue
            for side in ("left", "right"):
                rows = [row for row in regiments if checkpoint_key(row) == checkpoint_key(total) and row["side"] == side]
                self.assertEqual(sum(int(row["alive"]) for row in rows), int(total[f"{side}_alive"]))
                self.assertEqual(sum(int(row["alive"]) for row in rows if row["panic"] == "1"),
                                 int(total[f"{side}_panicking_alive"]))
                self.assertEqual(sum(int(row["direct_enemy_count"]) > 0 for row in rows),
                                 int(total[f"{side}_regiments_with_direct_enemy"]))

    def test_field_forks_use_live_asymmetric_command_chains(self):
        with tempfile.TemporaryDirectory() as temporary:
            scratch = Path(temporary)
            outputs = []
            options = ["--field", "--episodes", "3", "--seed", "45", "--horizon-seconds", "2"]
            for name in ("first", "repeat"):
                output = scratch / name
                result = subprocess.run([EXECUTABLE, "--out", output, *options],
                                        capture_output=True, text=True)
                self.assertEqual(result.returncode, 0, result.stderr)
                outputs.append([(output / name).read_bytes() for name in
                                ("trials.csv", "manifest.jsonl", "summary.json")])
            self.assertEqual(*outputs)
        rows = list(csv.DictReader(outputs[0][0].decode().splitlines()))
        forks = [json.loads(line) for line in outputs[0][1].splitlines()]
        summary = json.loads(outputs[0][2])
        self.assertEqual(summary["complete_forks"], len(forks))
        self.assertGreaterEqual(summary["incomplete_forks"], 0)
        self.assertGreaterEqual(summary["unsupported_support_forks"], 0)
        self.assertTrue(forks)
        self.assertEqual({row["split"] for row in rows}, {"train", "val", "test"})
        self.assertEqual({int(row["episode"]) for row in rows}, {fork["episode"] for fork in forks})
        self.assertEqual(len(forks), len({fork["episode"] for fork in forks}))
        self.assertTrue(any(fork["decision_tick"] >= 1200 for fork in forks))
        self.assertTrue(any(fork["decision_tick"] < 900 for fork in forks))
        self.assertTrue(any(fork["opponent_mission"] != fork["army_mission"] for fork in forks))
        self.assertTrue(any(fork["decision_tick"] >= 1200 and fork["parent_reports_received"] > 0
                            for fork in forks))
        self.assertTrue(any(row["action"] in {"attack", "flank"} for row in rows))
        by_start = {}
        for fork in forks:
            self.assertEqual(by_start.setdefault(fork["start_id"], fork["split"]), fork["split"])
            self.assertEqual(fork["role"], "regiment")
            self.assertEqual(fork["continuation"], "frozen")
            self.assertEqual(fork["intervention"], "regiment_execution_order")
            self.assertEqual(fork["source"], "generated_field")
            self.assertIs(fork["eligible"], True)
            self.assertIs(fork["panic"], False)
            self.assertIs(fork["player_controlled"], False)
            self.assertGreater(fork["army_task"], 0)
            self.assertGreater(fork["group_task"], 0)
            self.assertGreater(fork["regiment_task"], 0)
            branches = [row for row in rows if int(row["episode"]) == fork["episode"]]
            self.assertGreaterEqual(len(branches), 2)
            self.assertEqual([row["action"] for row in branches if row["baseline"] == "1"], ["fsm"])
            self.assertEqual(set(row["action"] for row in branches), set(fork["branches"]))
            self.assertTrue(all(branch["applied"] for branch in fork["branches"].values()))
            self.assertTrue(all(type(branch["task_success"]) is bool for branch in fork["branches"].values()))
            self.assertEqual({row["split"] for row in branches}, {fork["split"]})
            state = [field for field in branches[0] if field.startswith("f_state_")]
            self.assertEqual(len({tuple(row[field] for field in state) for row in branches}), 1)
            for row in branches:
                self.assertEqual(float(row["f_state_elapsed_s"]) * 20, fork["decision_tick"])
                self.assertGreaterEqual(float(row["f_state_own_initial"]), 20)
                self.assertGreater(float(row["f_state_own_living"]), 0)
                self.assertEqual(row["f_state_panic"], "0")
                if row["action"] in {"attack", "flank"}:
                    self.assertGreater(float(row["f_state_enemy_count_known"]), 0)

    def test_field_rejects_legacy_duel_modes(self):
        with tempfile.TemporaryDirectory() as temporary:
            scratch = Path(temporary)
            result = subprocess.run([EXECUTABLE, "--out", scratch, "--field", "--episodes", "1", "--seed", "45",
                                     "--duel", "fsm", "fsm"], capture_output=True, text=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("--field", result.stderr)
            self.assertEqual(list(scratch.iterdir()), [])

    def test_paired_trials_share_live_decision_state(self):
        with tempfile.TemporaryDirectory() as temporary:
            scratch = Path(temporary)
            outputs = []
            for name in ("first", "repeat"):
                path = scratch / name
                subprocess.run([EXECUTABLE, "--out", path, "--episodes", "10", "--seed", "45", *LEGACY_LIMITS],
                               check=True)
                outputs.append((path / "trials.csv").read_bytes())
        self.assertEqual(*outputs)
        rows = list(csv.DictReader(outputs[0].decode().splitlines()))
        self.assertEqual(len(rows), 50)
        self.assertEqual({row["split"] for row in rows}, {"train", "val", "test"})
        self.assertEqual({row["mission"] for row in rows}, MISSIONS)
        self.assertGreater(len({row["f_state_elapsed_s"] for row in rows}), 1)
        self.assertTrue(any(float(row["f_state_elapsed_s"]) > 0 for row in rows))
        self.assertTrue(any(float(row["f_state_army_living_known"]) >
                            float(row["f_state_brigade_living_known"]) >
                            float(row["f_state_own_living"]) for row in rows))
        for episode in range(10):
            branches = [row for row in rows if int(row["episode"]) == episode]
            self.assertEqual({row["action"] for row in branches}, ACTIONS)
            fixed = [key for key in branches[0] if key.startswith("f_state_")]
            self.assertEqual(len({tuple(row[key] for key in fixed) for row in branches}), 1)
            self.assertEqual([row["action"] for row in branches if row["baseline"] == "1"], ["fsm"])
        self.assertTrue(all(math.isfinite(float(value)) for row in rows for key, value in row.items()
                            if key in METRICS or key == "utility" or key.startswith("f_")))
        self.assertTrue(all(row["win"] in {"0", "1"} for row in rows))
        self.assertTrue(any(len({row["utility"] for row in rows if int(row["episode"]) == episode}) > 1
                            for episode in range(10)))

    def test_duel_accepts_exported_policy_and_keeps_a_repeated_order(self):
        with tempfile.TemporaryDirectory() as temporary:
            scratch = Path(temporary)
            trials = scratch / "trials"
            subprocess.run([EXECUTABLE, "--out", trials, "--episodes", "1", "--seed", "45", *LEGACY_LIMITS],
                           check=True)
            policy = scratch / "hold.json"
            write_policy(policy, (trials / "trials.csv").read_text().splitlines()[0].split(","))
            outcome = scratch / "duel"
            result = subprocess.run([EXECUTABLE, "--out", outcome, "--episodes", "5", "--seed", "45",
                                     "--duel", policy, "fsm", *LEGACY_LIMITS], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            with (outcome / "duels.csv").open(newline="") as records:
                rows = list(csv.DictReader(records))
            blocked = scratch / "blocked"
            subprocess.run([EXECUTABLE, "--out", blocked, "--episodes", "1", "--seed", "45",
                            "--duel", policy, "fsm", "--horizon-seconds", "180", "--max-switches", "0"],
                           check=True)
            with (blocked / "duels.csv").open(newline="") as records:
                self.assertEqual(next(csv.DictReader(records))["left_switches"], "0")
        self.assertEqual({row["mission"] for row in rows}, MISSIONS)
        self.assertTrue(any(int(row["left_switches"]) == 1 for row in rows))
        self.assertTrue(all(int(row[key]) <= 1 for row in rows for key in ("left_switches", "right_switches")))
        for row in rows:
            self.assertIn(row["winner"], {"-1", "0", "1"})
            self.assertEqual(row["winner"] != "-1", row["outcome"] == "victory")
            self.assertAlmostEqual(float(row["left_utility"]), -float(row["right_utility"]))

    def test_continuation_keeps_fork_features_and_changes_later_results(self):
        with tempfile.TemporaryDirectory() as temporary:
            scratch = Path(temporary)
            frozen = scratch / "frozen"
            continued = scratch / "continued"
            options = ["--episodes", "3", "--seed", "45", *LEGACY_LIMITS]
            subprocess.run([EXECUTABLE, "--out", frozen, *options], check=True)
            frozen_reader = csv.DictReader((frozen / "trials.csv").read_text().splitlines())
            policy = scratch / "hold.json"
            write_policy(policy, frozen_reader.fieldnames)
            result = subprocess.run([EXECUTABLE, "--out", continued, *options, "--continue-with", policy],
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            continued_reader = csv.DictReader((continued / "trials.csv").read_text().splitlines())
            frozen_rows = list(frozen_reader)
            continued_rows = list(continued_reader)
        self.assertEqual(len(frozen_rows), len(continued_rows))
        self.assertTrue(any(frozen_row["mission_score"] != continued_row["mission_score"]
                            for frozen_row, continued_row in zip(frozen_rows, continued_rows)))
        for frozen_row, continued_row in zip(frozen_rows, continued_rows):
            for name in frozen_row:
                if name.startswith("f_") or name in {"episode", "action", "mission", "split", "baseline"}:
                    self.assertEqual(frozen_row[name], continued_row[name])

    def test_experimental_trials_keep_fork_features_in_both_trial_modes(self):
        flags = ["--bounded-field", "--recover-attack", "--rout-victory"]
        with tempfile.TemporaryDirectory() as temporary:
            scratch = Path(temporary)
            options = ["--episodes", "3", "--seed", "45", *LEGACY_LIMITS]
            control = scratch / "control"
            subprocess.run([EXECUTABLE, "--out", control, *options], check=True)
            reader = csv.DictReader((control / "trials.csv").read_text().splitlines())
            policy = scratch / "hold.json"
            write_policy(policy, reader.fieldnames)
            control_rows = list(reader)
            for name, mode in (("frozen", []), ("continued", ["--continue-with", policy])):
                treatment = scratch / name
                subprocess.run([EXECUTABLE, "--out", treatment, *options, *mode, *flags], check=True)
                self.assertEqual({entry.name for entry in treatment.iterdir()}, {"trials.csv"})
                treatment_reader = csv.DictReader((treatment / "trials.csv").read_text().splitlines())
                self.assertEqual(treatment_reader.fieldnames, reader.fieldnames)
                treatment_rows = list(treatment_reader)
                self.assertEqual(len(treatment_rows), len(control_rows))
                for base, changed in zip(control_rows, treatment_rows):
                    for column in reader.fieldnames:
                        if column.startswith("f_") or column in {"episode", "action", "mission", "split", "baseline"}:
                            self.assertEqual(base[column], changed[column])

    def test_audit_scores_only_the_holdout_forks(self):
        with tempfile.TemporaryDirectory() as temporary:
            scratch = Path(temporary)
            trials = scratch / "trials"
            audit = scratch / "audit"
            models = scratch / "models"
            models.mkdir()
            options = ["--episodes", "8", "--seed", "45", *LEGACY_LIMITS]
            subprocess.run([EXECUTABLE, "--out", trials, *options], check=True)
            reader = csv.DictReader((trials / "trials.csv").read_text().splitlines())
            actions = dict(zip("ABCD", ("hold", "attack", "flank", "withdraw")))
            for name, action in actions.items():
                write_policy(models / f"{name}.json", reader.fieldnames, action)
            test_forks = {row["episode"]: row for row in reader if row["split"] == "test" and row["baseline"] == "1"}
            command = [EXECUTABLE, "--out", audit, *options, "--audit", models]
            result = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual({entry.name for entry in audit.iterdir()}, {"audit.csv"})
            experimental = scratch / "experimental_audit"
            subprocess.run([EXECUTABLE, "--out", experimental, *options, "--audit", models,
                            "--bounded-field", "--recover-attack", "--rout-victory"], check=True)
            self.assertEqual({entry.name for entry in experimental.iterdir()}, {"audit.csv"})
            self.assertEqual((audit / "audit.csv").read_bytes(), (experimental / "audit.csv").read_bytes())
            reader = csv.DictReader((audit / "audit.csv").read_text().splitlines())
            self.assertEqual(reader.fieldnames,
                             ["episode", "mission", "eligible", "own_living", "panic", "commander", *actions])
            rows = list(reader)
            for invalid in (["--duel", "fsm", "fsm"], ["--continue-with", "fsm"]):
                result = subprocess.run([*command, *invalid], capture_output=True, text=True)
                self.assertNotEqual(result.returncode, 0)
        self.assertEqual([row["episode"] for row in rows], ["2", "7"])
        for row in rows:
            trial = test_forks[row["episode"]]
            self.assertEqual(row["mission"], trial["mission"])
            self.assertEqual(float(row["own_living"]), float(trial["f_state_own_living"]))
            self.assertEqual(row["panic"], trial["f_state_panic"])
            self.assertIn(row["commander"], {"0", "1"})
            expected_eligible = row["commander"] == "1" and int(row["own_living"]) > 0 and row["panic"] == "0"
            self.assertEqual(row["eligible"], str(int(expected_eligible)))
            self.assertEqual({name: row[name] for name in actions}, actions)


if __name__ == "__main__":
    unittest.main()
