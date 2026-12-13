import csv
import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


EXECUTABLE = Path(sys.argv.pop(1))


class RegimentPilotTests(unittest.TestCase):
    def generate(self, directory, seed):
        subprocess.run(
            [EXECUTABLE, "--out", directory, "--episodes", "12", "--seed", str(seed)],
            check=True,
        )
        return tuple((directory / name).read_bytes() for name in ("trials.csv", "replays.jsonl"))

    def test_trial_branches_share_the_pre_decision_state_and_produce_real_outcomes(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            trials, replays = self.generate(output / "first", 45)
            self.assertEqual((trials, replays), self.generate(output / "repeat", 45))
            self.assertNotEqual(trials, self.generate(output / "different", 46)[0])

        rows = list(csv.DictReader(trials.decode().splitlines()))
        by_branch = {(int(row["episode"]), row["action"]): row for row in rows}
        self.assertEqual(len(by_branch), len(rows))
        self.assertEqual({row["split"] for row in rows}, {"train", "val", "test"})
        self.assertEqual({episode for episode, _ in by_branch}, set(range(12)))
        first_frames = {}
        finals = {}
        moved = {"flank": 0, "withdraw": 0}
        for record in map(json.loads, replays.splitlines()):
            key = record["episode"], record["action"]
            self.assertIn(key, by_branch)
            self.assertNotIn(key, finals)
            frames = record["frames"]
            self.assertGreater(len(frames), 1)
            self.assertEqual(frames[0], first_frames.setdefault(key[0], frames[0]))
            for frame in frames:
                self.assertEqual({unit[0] for unit in frame["units"]}, {0, 1})
                self.assertTrue(all(len(unit) == 4 for unit in frame["units"]))
            self.assertTrue(all(a["t"] < b["t"] for a, b in zip(frames, frames[1:])))
            if key[1] in moved:
                start = next(unit for unit in frames[0]["units"] if unit[0] == 0)
                moved[key[1]] += any(
                    math.hypot(unit[1] - start[1], unit[2] - start[2]) > 1
                    for frame in frames for unit in frame["units"] if unit[0] == 0
                )
            finals[key] = frames[-1]["units"]
            row = by_branch[key]
            self.assertEqual(sum(u[3] for u in finals[key] if u[0] == 0), int(row["own_alive"]))
            self.assertEqual(sum(u[3] for u in finals[key] if u[0] == 1), int(row["enemy_alive"]))
            self.assertIn(row["win"], {"0", "1"})
            self.assertTrue(math.isfinite(float(row["utility"])))
            self.assertTrue(all(math.isfinite(float(value)) for name, value in row.items()
                                if name.startswith("f_")))
        self.assertEqual(by_branch.keys(), finals.keys())
        for action, count in moved.items():
            self.assertGreaterEqual(count, 7, f"{action} should move the formation in most trials")
        different_outcomes = 0
        for episode in range(12):
            branches = {action: row for (identifier, action), row in by_branch.items()
                        if identifier == episode}
            self.assertEqual(branches.keys(), {"fsm", "hold", "attack", "flank", "withdraw"})
            self.assertEqual([action for action, row in branches.items() if row["baseline"] == "1"],
                             ["fsm"])
            self.assertEqual(len({row["split"] for row in branches.values()}), 1)
            state_columns = [name for name in branches["fsm"] if name.startswith("f_state_")]
            self.assertTrue(state_columns)
            self.assertEqual(len({tuple(row[name] for name in state_columns)
                                  for row in branches.values()}), 1)
            different_outcomes += len({row["utility"] for row in branches.values()}) > 1
        self.assertGreater(different_outcomes, 0)
        self.assertEqual(len({str(frame["units"]) for frame in first_frames.values()}), 12)


if __name__ == "__main__":
    unittest.main()
