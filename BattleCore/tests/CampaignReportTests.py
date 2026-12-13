import csv
from html.parser import HTMLParser
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


SCRIPT = Path(__file__).resolve().parents[1] / "tools" / "campaign_report.py"
DUEL_FIELDS = ("episode", "mission", "winner", "left_mission", "right_mission",
               "left_utility", "right_utility", "left_alive", "right_alive",
               "left_switches", "right_switches")
ACTIVITY_FIELDS = (
    "episode", "mission", "seconds", "attacks_launched", "hits", "deaths",
    "last_attack_seconds", "last_death_seconds", "left_alive", "right_alive",
    "left_panicking_alive", "right_panicking_alive", "left_regiments_with_direct_enemy",
    "right_regiments_with_direct_enemy", "nearest_opposition_m",
)


class ReportDocument(HTMLParser):
    def __init__(self, source):
        super().__init__()
        self.tables = {}
        self.external = []
        self.table = None
        self.row = None
        self.cell = None
        self.feed(source)

    def handle_starttag(self, tag, attrs):
        attrs = dict(attrs)
        if "src" in attrs or (tag == "link" and "href" in attrs):
            self.external.append(attrs)
        if tag == "table":
            self.table = attrs.get("id")
            self.tables[self.table] = []
        elif tag == "tr" and self.table:
            self.row = []
        elif tag in ("td", "th") and self.row is not None:
            self.cell = []

    def handle_data(self, data):
        if self.cell is not None:
            self.cell.append(data)

    def handle_endtag(self, tag):
        if tag in ("td", "th") and self.cell is not None:
            self.row.append("".join(self.cell).strip())
            self.cell = None
        elif tag == "tr" and self.row is not None:
            self.tables[self.table].append(self.row)
            self.row = None
        elif tag == "table":
            self.table = None


class CampaignReportTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        self.run = root / "training"
        self.tournament = root / "tournament"
        self.output = root / "results" / "report.html"
        self.summary = root / "tournament-summary.json"
        self.run.mkdir()
        self.tournament.mkdir()

    def write_report(self, **metadata):
        metrics = {
            "count": 10, "d_gain": .06, "objective_gain": .13, "utility_gain": .04,
            "mission_score": .80, "baseline_mission_score": .75, "combat": .58,
            "baseline_combat": .51, "preservation": .67, "baseline_preservation": .63,
            "win_rate": .1, "baseline_win_rate": 0.0, "fully_scored_rate": .2,
            "baseline_fully_scored_rate": .1, "own_alive": 27.1, "baseline_own_alive": 28.1,
            "enemy_alive": 10.3, "baseline_enemy_alive": 12.3, "enemy_alive_reduction": 2.0,
            "penalty_total": .05, "baseline_penalty_total": .07,
            "actions": {"attack": 9, "fsm": 1}, "baseline_actions": {"fsm": 10},
        }
        report = {
            "status": "complete", "device": "NVIDIA <test>", "seed": 771,
            "budget_seconds": 1200, "elapsed_seconds": 25, "steps_per_model": 750,
            "episodes": {"train": 100, "val": 5, "test": 10}, "shards": 2, "training_pairs": 400,
            "models": {name: {"best_step": 750, "best_validation": {**metrics, "count": 5},
                             "test": {**metrics, "missions": {"attack": metrics}}} for name in "ABCD"},
            "history": [{"elapsed_seconds": elapsed, "steps_per_model": steps,
                         "models": {name: {"d_gain": gain, "objective_gain": gain * 2, "training_loss": .25}
                                    for name in "ABCD"}} for elapsed, steps, gain in ((1.0, 20, -.01),
                                                                                     (25.0, 750, .06))],
        }
        (self.run / "report.json").write_text(json.dumps({**report, **metadata}), encoding="utf-8")

    def write_duels(self, orientation, rows, outcomes=None, *, root=None,
                    mission="attack", left_alive=27, right_alive=21):
        folder = (root or self.tournament) / orientation
        folder.mkdir(exist_ok=True)
        with (folder / "duels.csv").open("w", newline="", encoding="utf-8") as stream:
            writer = csv.writer(stream)
            writer.writerow(DUEL_FIELDS if outcomes is None else (*DUEL_FIELDS, "outcome"))
            for episode, winner in rows:
                values = (episode, mission, winner, .8, .4, .6, .2, left_alive, right_alive, 2, 0)
                writer.writerow(values if outcomes is None else (*values, outcomes[episode]))

    def generate(self, early=None, timers=None, early_seconds=None, activity=None, rout_study=None):
        comparison = ["--early", str(early)] if early else []
        if early_seconds is not None:
            comparison.extend(["--early-seconds", str(early_seconds)])
        if timers:
            comparison.extend(["--timers", str(timers)])
        if activity:
            comparison.extend(["--activity", str(activity)])
        if rout_study:
            comparison.extend(["--rout-study", str(rout_study)])
        return subprocess.run(
            [sys.executable, "-B", str(SCRIPT), "--run", str(self.run), "--tournament",
             str(self.tournament), "--out", str(self.output), "--summary", str(self.summary), *comparison],
            capture_output=True, text=True,
            encoding="utf-8",
        )

    def render(self):
        self.write_report()
        result = self.generate()
        self.assertEqual(result.returncode, 0, result.stderr)
        source = self.output.read_text(encoding="utf-8")
        return source, ReportDocument(source)

    def test_creates_an_offline_snapshot_with_escaped_metadata(self):
        source, document = self.render()
        self.assertEqual(document.external, [])
        self.assertIn("NVIDIA &lt;test&gt;", source)
        self.assertNotIn("checkpoint-comparison", document.tables)
        self.assertNotIn("activity", document.tables)
        summary = json.loads(self.summary.read_text(encoding="utf-8"))
        self.assertEqual(set(summary), {"bouts", "paired_episodes", "pairs"})

    def test_holdout_compares_branch_scores_and_living_counts_with_fsm(self):
        _, document = self.render()
        row = document.tables["holdout"][1]
        self.assertEqual(row[1:], ["10", "0,800", "0,750", "+0,060", "+0,130",
                                   "27,1", "28,1", "10,3", "12,3"])

    def test_tournament_counts_winners_after_swapping_sides(self):
        self.write_duels("A-B", [(3, 0), (4, 1), (6, -1), (9, 0)])
        self.write_duels("B-A", [(3, 1), (4, 1), (6, -1)])
        _, document = self.render()
        row = document.tables["tournament"][1]
        self.assertEqual(row, ["A — B", "7", "4", "1", "2", "3"])
        self.assertIn(["A слева", "4", "2", "1", "1"], document.tables["pair-A-B"])
        self.assertIn(["A справа", "3", "2", "0", "1"], document.tables["pair-A-B"])

    def test_missing_reverse_orientation_retains_bouts_but_has_no_paired_episodes(self):
        self.write_duels("fsm-A", [(5, 0)])
        _, document = self.render()
        self.assertIn(["A — FSM", "1", "0", "1", "0", "0"], document.tables["tournament"])

    def test_summary_splits_draws_and_timeouts_in_paired_and_mission_totals(self):
        self.write_duels("A-B", [(3, -1), (6, 0)], {3: "draw", 6: "victory"})
        self.write_duels("B-A", [(3, 0), (6, -1), (9, -1)], {3: "victory", 6: "timeout", 9: "timeout"})
        _, document = self.render()
        summary = json.loads(self.summary.read_text(encoding="utf-8"))
        self.assertEqual(summary["paired_episodes"], 2)
        pair, = summary["pairs"]
        self.assertEqual(pair["paired"]["unresolved"], 2)
        self.assertEqual(pair["paired"]["episodes_with_unresolved_bout"], 2)
        self.assertEqual(pair["missions"]["attack"]["draws"], 1)
        self.assertEqual(pair["missions"]["attack"]["timeouts"], 2)
        self.assertEqual(pair["paired"]["mean_deltas"]["alive"], 0)
        self.assertEqual(pair["averages"]["first"]["alive"], 23.4)
        self.assertIn(["Атака", "5", "1", "1", "3", "1", "2", "0,560", "0,640"],
                      document.tables["pair-A-B-missions"])

    def write_checkpoint_pairings(self):
        early = self.run.parent / "early-tournament"
        early.mkdir()
        for policy in "ABCD":
            self.write_duels(f"{policy}-fsm", [(4, 0)], root=early, left_alive=30, right_alive=20)
            self.write_duels(f"fsm-{policy}", [(4, 0)], root=early, left_alive=26, right_alive=24)
            self.write_duels(f"{policy}-fsm", [(4, 0)], left_alive=36, right_alive=10)
            self.write_duels(f"fsm-{policy}", [(4, -1)], left_alive=17, right_alive=21)
        return early

    def test_checkpoint_comparison_counts_both_sides_and_excludes_early_bouts_from_final_total(self):
        self.write_report()
        early = self.write_checkpoint_pairings()
        result = self.generate(early)
        self.assertEqual(result.returncode, 0, result.stderr)
        summary = json.loads(self.summary.read_text(encoding="utf-8"))
        self.assertEqual(summary["bouts"], 8)
        row = summary["checkpoint_comparison"][0]
        self.assertEqual(row["model"], "A")
        self.assertEqual(row["episodes"], 1)
        self.assertEqual(row["early"]["wins"], 1)
        self.assertEqual(row["early"]["losses"], 1)
        self.assertEqual(row["early"]["mean_survivor_delta"], 4)
        self.assertEqual(row["final"]["unresolved"], 1)
        self.assertEqual(row["final"]["mean_survivor_delta"], 15)
        source = self.output.read_text(encoding="utf-8")
        self.assertIn("180 игровых секунд", source)
        document = ReportDocument(source)
        self.assertEqual(len(document.tables["checkpoint-comparison"]), 5)
        self.assertIn("5:30 · исходы", document.tables["checkpoint-comparison"][0])
        self.assertEqual(document.tables["checkpoint-comparison"][1],
                         ["A", "1", "1 / 1 / 0", "0,600 / 0,600", "+4,0",
                          "1 / 0 / 1", "0,600 / 0,600", "+15,0"])

    def test_checkpoint_comparison_requires_every_baseline_orientation(self):
        self.write_report()
        early = self.write_checkpoint_pairings()
        (early / "fsm-D" / "duels.csv").unlink()
        result = self.generate(early)
        self.assertEqual(result.returncode, 1)
        self.assertIn("fsm-D", result.stderr)
        self.assertFalse(self.output.exists())

    def test_checkpoint_comparison_rejects_different_episodes_or_missions(self):
        self.write_report()
        early = self.write_checkpoint_pairings()
        for episode, mission in ((5, "attack"), (4, "defend")):
            with self.subTest(episode=episode, mission=mission):
                self.write_duels("fsm-C", [(episode, 0)], root=early, mission=mission)
                result = self.generate(early)
                self.assertEqual(result.returncode, 1)
                self.assertIn("fsm-C", result.stderr)
                self.assertFalse(self.output.exists())

    def test_rejects_unknown_winner_codes(self):
        self.write_report()
        self.write_duels("A-B", [(4, 2)])
        result = self.generate()
        self.assertEqual(result.returncode, 1)
        self.assertIn("winner", result.stderr)
        self.assertFalse(self.output.exists())

    def test_hour_campaign_displays_configured_rules_and_checkpoint_times(self):
        self.write_report(budget_seconds=3600, horizon_seconds=600, max_switches=30)
        early = self.write_checkpoint_pairings()
        result = self.generate(early, early_seconds=1200)
        self.assertEqual(result.returncode, 0, result.stderr)
        source = self.output.read_text(encoding="utf-8")
        self.assertIn("600 игровых секунд", source)
        self.assertIn("30 смен на сторону", source)
        self.assertNotIn("зафиксированной политике", source)
        self.assertNotIn("5:30", source)
        headings = ReportDocument(source).tables["checkpoint-comparison"][0]
        self.assertIn("20:00 · исходы", headings)
        self.assertIn("60:00 · исходы", headings)

        result = self.generate(early)
        self.assertEqual(result.returncode, 0, result.stderr)
        headings = ReportDocument(self.output.read_text(encoding="utf-8")).tables["checkpoint-comparison"][0]
        self.assertIn("Промежуточная точка · исходы", headings)
        self.assertNotIn("20:00 · исходы", headings)

    def test_explicit_early_time_requires_matchups_and_precedes_final_budget(self):
        self.write_report(budget_seconds=3600, horizon_seconds=600, max_switches=30)
        early = self.write_checkpoint_pairings()
        for folder, seconds in ((None, 1200), (early, 0), (early, 3600)):
            with self.subTest(folder=folder, seconds=seconds):
                result = self.generate(folder, early_seconds=seconds)
                self.assertEqual(result.returncode, 1, result.stderr)
                self.assertIn("--early-seconds", result.stderr)
                self.assertFalse(self.output.exists())

    def write_timers(self):
        root = self.run.parent / "timers"
        for cap in (6, 30):
            for orientation in ("D-fsm", "fsm-D"):
                folder = root / str(cap) / orientation
                folder.mkdir(parents=True)
                winner = int(orientation == "fsm-D") if cap == 6 else -1
                outcome = "victory" if cap == 6 else "draw"
                with (folder / "checkpoints.csv").open("w", newline="", encoding="utf-8") as stream:
                    writer = csv.writer(stream)
                    writer.writerow(("episode", "mission", "seconds", "winner", "outcome",
                                     "left_alive", "right_alive", "left_switches", "right_switches"))
                    writer.writerow((4, "attack", 180, -1, "running", 20, 20, 1, 0))
                    for seconds in (300, 600, 900):
                        writer.writerow((4, "attack", seconds, winner, outcome, 20, 20, 1, 0))
        return root

    def test_timers_compare_each_cap_and_exclude_timer_bouts_from_tournament(self):
        self.write_report()
        result = self.generate(timers=self.write_timers())
        self.assertEqual(result.returncode, 0, result.stderr)
        summary = json.loads(self.summary.read_text(encoding="utf-8"))
        self.assertEqual(summary["bouts"], 0)
        self.assertEqual(summary["timers"]["paired_episodes_per_cap"], 1)
        self.assertEqual(summary["timers"]["checkpoints"][-1], {
            "seconds": 900, "caps": {
                "6": {"wins": 2, "losses": 0, "draws": 0, "timeouts": 0},
                "30": {"wins": 0, "losses": 0, "draws": 2, "timeouts": 0},
            },
        })
        document = ReportDocument(self.output.read_text(encoding="utf-8"))
        self.assertEqual(document.tables["timers"][1:], [
            ["180", "0 / 0 / 0 / 2", "0 / 0 / 0 / 2"],
            ["300", "2 / 0 / 0 / 0", "0 / 0 / 2 / 0"],
            ["600", "2 / 0 / 0 / 0", "0 / 0 / 2 / 0"],
            ["900", "2 / 0 / 0 / 0", "0 / 0 / 2 / 0"],
        ])

    def test_timers_reject_missing_checkpoints_different_episodes_or_missions_and_changed_results(self):
        self.write_report()
        root = self.write_timers()
        path = root / "6" / "fsm-D" / "checkpoints.csv"
        valid = path.read_text(encoding="utf-8")
        for invalid in (
            valid.rsplit("\n", 2)[0] + "\n",
            valid.replace("4,attack", "5,attack"),
            valid.replace("4,attack", "4,defend"),
            valid.replace("900,1,victory", "900,0,victory"),
            valid.replace("180,-1,running,20,20,1,0", "180,-1,running,20,20,7,0"),
            valid.replace("180,-1,running,20,20,1,0", "180,-1,running,20,20,1,2"),
            valid.replace("900,1,victory,20,20,1,0", "900,1,victory,19,20,1,0"),
            valid.replace("900,1,victory,20,20,1,0", "900,1,victory,20,20,2,0"),
        ):
            with self.subTest(data=invalid):
                path.write_text(invalid, encoding="utf-8")
                result = self.generate(timers=root)
                self.assertEqual(result.returncode, 1, result.stderr)
                self.assertIn("fsm-D", result.stderr)
                self.assertFalse(self.output.exists())

    def write_activity(self, timers):
        root = self.run.parent / "telemetry"
        for cap in (6, 30):
            for orientation in ("D-fsm", "fsm-D"):
                folder = root / str(cap) / orientation
                folder.mkdir(parents=True)
                if cap == 30:
                    checkpoints = timers / str(cap) / orientation / "checkpoints.csv"
                    content = checkpoints.read_text(encoding="utf-8")
                    checkpoints.write_text(content.replace("300,-1,draw", "300,-1,timeout")
                                                   .replace("600,-1,draw", "600,-1,timeout"),
                                           encoding="utf-8")
                with (folder / "activity.csv").open("w", newline="", encoding="utf-8") as stream:
                    writer = csv.writer(stream)
                    writer.writerow(ACTIVITY_FIELDS)
                    writer.writerow((4, "attack", 180, 0, 0, 0, "", "", 20, 20, 0, 0, 0, 0, ""))
                    writer.writerow((4, "attack", 300, 0, 0, 0, "", "", 20, 20, 0, 1, 0, 1, 82.4))
                    if cap == 6 and orientation == "fsm-D":
                        for seconds in (600, 900):
                            writer.writerow((4, "attack", seconds, 0, 0, 0, "", "", 20, 20, 0, 1, 0, 1, 82.4))
                    elif cap == 30:
                        if orientation == "D-fsm":
                            writer.writerow((4, "attack", 600, 0, 0, 0, "", "", 20, 20, 20, 0, 1, 2, 46))
                        else:
                            writer.writerow((4, "attack", 600, 3, 0, 0, 597.2, "", 20, 20, 0, 20, 3, 1, 7))
                        last_attack = 597.2 if orientation == "fsm-D" else ""
                        writer.writerow((4, "attack", 900, 0, 0, 0, last_attack, "", 20, 20, 0, 0, 1, 1, 66))
        return root

    def test_activity_summarizes_running_and_quiet_intervals_with_both_caps(self):
        self.write_report()
        timers = self.write_timers()
        result = self.generate(timers=timers, activity=self.write_activity(timers))
        self.assertEqual(result.returncode, 0, result.stderr)
        document = ReportDocument(self.output.read_text(encoding="utf-8"))
        self.assertEqual(document.tables["activity"][1:], [
            ["0–180", "2 / 2 / 0 / 0", "2 / 2 / 0 / 0"],
            ["180–300", "0 / 0 / 0 / 0", "2 / 2 / 0 / 0"],
            ["300–600", "0 / 0 / 0 / 0", "2 / 1 / 1 / 1"],
            ["600–900", "0 / 0 / 0 / 0", "0 / 0 / 0 / 0"],
        ])
        summary = json.loads(self.summary.read_text(encoding="utf-8"))
        self.assertEqual(summary["activity"]["intervals"][2], {
            "start_seconds": 300, "end_seconds": 600,
            "caps": {
                "6": {"running": 0, "quiet": 0, "quiet_bilateral_direct_contact": 0, "quiet_all_panicking": 0},
                "30": {"running": 2, "quiet": 1, "quiet_bilateral_direct_contact": 1, "quiet_all_panicking": 1},
            },
        })

    def write_rout_study(self):
        root = self.run.parent / "rout-study"
        variants = {
            "legacy": ((600, "timeout", "timeout", None), (600, "timeout", "timeout", 500)),
            "bounded": ((250, "victory", "elimination", 230), (600, "timeout", "timeout", None)),
            "recovery": ((600, "timeout", "timeout", 530), (600, "timeout", "timeout", None)),
            "combined": ((400, "victory", "rout", 375), (200, "draw", "double_rout", 190)),
        }
        for variant, cases in variants.items():
            for model_side, orientation in enumerate(("D-fsm", "fsm-D")):
                folder = root / variant / orientation
                folder.mkdir(parents=True)
                checkpoints, activity, resolution = [], [], []
                for episode, (elapsed, outcome, reason, attack_time) in enumerate(cases, 1):
                    winner = (model_side if episode == 1 else 1 - model_side) if outcome == "victory" else -1
                    if variant == "combined" and orientation == "fsm-D" and reason == "rout":
                        winner = 1 - model_side
                    resolution.append((episode, "attack", elapsed, outcome, winner, reason, 0))
                    previous = 0
                    for seconds in (180, 300, 600):
                        running = seconds < elapsed or outcome == "timeout"
                        checkpoints.append((episode, "attack", seconds, -1 if running else winner,
                                            "timeout" if running else outcome, 20, 20, 1, 0))
                        attacks = int(attack_time is not None and previous < attack_time <= seconds)
                        stamp = attack_time if attack_time is not None and attack_time <= seconds else ""
                        activity.append((episode, "attack", seconds, attacks, 0, 0, stamp, "",
                                         20, 20, 0, 0, 0, 0, ""))
                        previous = seconds
                sources = [
                    ("checkpoints.csv", ("episode", "mission", "seconds", "winner", "outcome",
                                         "left_alive", "right_alive", "left_switches", "right_switches"), checkpoints),
                    ("activity.csv", ACTIVITY_FIELDS, activity),
                ]
                if variant != "legacy":
                    sources.append(("resolution.csv", ("episode", "mission", "elapsed_seconds", "outcome",
                                                       "winner", "reason", "recoveries"), resolution))
                for filename, headers, rows in sources:
                    with (folder / filename).open("w", newline="", encoding="utf-8") as stream:
                        writer = csv.writer(stream)
                        writer.writerow(headers)
                        writer.writerows(rows)
        return root

    def test_rout_study_counts_reopened_fights_including_late_terminal_intervals(self):
        self.write_report(horizon_seconds=600, max_switches=30)
        result = self.generate(rout_study=self.write_rout_study())
        self.assertEqual(result.returncode, 0, result.stderr)
        summary = json.loads(self.summary.read_text(encoding="utf-8"))
        self.assertEqual(summary["bouts"], 0)
        study = summary["rout_study"]
        self.assertEqual((study["seconds"], study["paired_episodes"], study["legacy_quiet_timeouts"]), (600, 2, 2))
        metrics = ("wins", "losses", "draws", "timeouts", "rout_resolved", "quiet", "legacy_quiet_with_attacks")
        self.assertEqual({name: tuple(counts[key] for key in metrics) for name, counts in study["variants"].items()}, {
            "legacy": (0, 0, 0, 4, 0, 2, 0),
            "bounded": (2, 0, 0, 2, 0, 2, 0),
            "recovery": (0, 0, 0, 4, 0, 2, 2),
            "combined": (1, 1, 2, 0, 4, 0, 2),
        })
        self.assertEqual(study["variants"]["combined"]["double_rout"], 2)
        source = self.output.read_text(encoding="utf-8")
        document = ReportDocument(source)
        self.assertEqual(len(document.tables["rout-study"]), 5)
        self.assertIn("Обучение в этом запуске использовало все три изменения", source)

    def test_rout_study_rejects_resolution_mismatches(self):
        self.write_report()
        root = self.write_rout_study()
        path = root / "combined" / "D-fsm" / "resolution.csv"
        valid = path.read_text(encoding="utf-8")
        for old, new in (("1,attack", "3,attack"), ("1,attack", "1,defend"), ("400", "300"),
                         ("victory,0", "victory,1"), ("draw,-1,double_rout", "draw,-1,rout"),
                         (",rout,0", ",rout,-1"), ("400", "nan")):
            with self.subTest(old=old, new=new):
                path.write_text(valid.replace(old, new), encoding="utf-8")
                result = self.generate(rout_study=root)
                self.assertEqual(result.returncode, 1, result.stderr)
                self.assertIn("resolution.csv", result.stderr)
                self.assertFalse(self.output.exists())

    def test_activity_requires_timer_checkpoints(self):
        self.write_report()
        result = self.generate(activity=self.run)
        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertIn("--activity requires --timers", result.stderr)

    def test_activity_rejects_mismatched_missions_survivors_and_missing_running_rows(self):
        self.write_report()
        timers = self.write_timers()
        activity = self.write_activity(timers)
        path = activity / "30" / "D-fsm" / "activity.csv"
        valid = path.read_text(encoding="utf-8")
        for invalid in (
            valid.replace("4,attack,600", "4,defend,600"),
            valid.replace("4,attack,600", "5,attack,600"),
            valid.replace("4,attack,600", "4,attack,601"),
            valid.replace("20,20,20,0", "21,20,20,0"),
            "\n".join(line for line in valid.splitlines() if not line.startswith("4,attack,600")),
        ):
            with self.subTest(data=invalid):
                path.write_text(invalid, encoding="utf-8")
                result = self.generate(timers=timers, activity=activity)
                self.assertEqual(result.returncode, 1, result.stderr)
                self.assertIn("activity.csv", result.stderr)
                self.assertFalse(self.output.exists())

    def test_activity_rejects_events_in_repeated_terminal_rows(self):
        self.write_report()
        timers = self.write_timers()
        activity = self.write_activity(timers)
        path = activity / "6" / "D-fsm" / "activity.csv"
        with path.open("a", newline="", encoding="utf-8") as stream:
            csv.writer(stream).writerow((4, "attack", 600, 1, 0, 0, 599, "", 20, 20, 0, 0, 0, 0, ""))
        result = self.generate(timers=timers, activity=activity)
        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertIn("terminal", result.stderr)


if __name__ == "__main__":
    unittest.main()
