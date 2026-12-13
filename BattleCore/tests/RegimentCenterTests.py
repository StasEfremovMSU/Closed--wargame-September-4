import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import threading
import unittest
from urllib.error import HTTPError
from urllib.request import urlopen

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import regiment_center


class RegimentCenterTests(unittest.TestCase):
    def test_api_lists_runs_and_replays_without_exposing_outside_paths(self):
        with TemporaryDirectory() as folder:
            root = Path(folder)
            run = root / "epoch-01"
            run.mkdir()
            (run / "report.json").write_text(json.dumps({
                "status": "running", "device": "CPU", "seed": 7,
                "episodes": {"train": 12, "val": 4, "test": 0},
                "epochs": 2, "history": [{"epoch": 1, "loss": 0.4, "val_gain": 0.2}],
                "evaluation": {"count": 0, "gain": 0, "baseline_win": 0,
                               "model_win": 0, "baseline_alive": 0, "model_alive": 0},
                "choices": [{"episode": 100, "baseline": "hold", "selected": "flank", "gain": 0.2}],
            }), encoding="utf-8")
            (run / "replays.jsonl").write_text(json.dumps({
                "episode": 100, "action": "flank", "frames": [
                    {"t": 0, "units": [[0, 1, 2, 1], [1, 7, 8, 1]]},
                    {"t": 1, "units": [[0, 2, 2, 1], [1, 7, 8, 0]]},
                ]}) + "\n", encoding="utf-8")
            server = regiment_center.make_server(root, 0)
            thread = threading.Thread(target=server.serve_forever, daemon=True)
            thread.start()
            try:
                base = f"http://127.0.0.1:{server.server_port}"
                runs = json.load(urlopen(base + "/api/runs"))
                self.assertEqual(runs[0]["id"], "epoch-01")
                replay = json.load(urlopen(base + "/api/runs/epoch-01/replays"))
                self.assertEqual(replay[0]["frames"][1]["units"][1][3], 0)
                index = json.load(urlopen(base + "/api/runs/epoch-01/episodes"))
                self.assertEqual(index, [{"episode": 100, "action": "flank"}])
                selected = json.load(urlopen(base + "/api/runs/epoch-01/replays?episode=101"))
                self.assertEqual(selected, [])
                with self.assertRaises(HTTPError) as error:
                    urlopen(base + "/api/runs/%2E%2E/replays")
                self.assertEqual(error.exception.code, 400)
            finally:
                server.shutdown()
                server.server_close()
                thread.join()

    def test_empty_root_and_partial_report_are_safe(self):
        with TemporaryDirectory() as folder:
            root = Path(folder)
            self.assertEqual(regiment_center.read_runs(root), [])
            (root / "partial").mkdir()
            (root / "partial" / "report.json").write_text("{", encoding="utf-8")
            self.assertEqual(regiment_center.read_runs(root)[0]["status"], "partial")

    def test_snapshot_embeds_real_run_data_without_script_injection_or_network(self):
        with TemporaryDirectory() as folder:
            root = Path(folder)
            run = root / "pilot"
            run.mkdir()
            (run / "report.json").write_text(json.dumps({
                "status": "trials_ready", "device": "CPU", "seed": 2,
                "episodes": {"train": 0, "val": 0, "test": 0}, "epochs": 0,
                "history": [], "evaluation": {}, "choices": [],
            }), encoding="utf-8")
            (run / "replays.jsonl").write_text(json.dumps({
                "episode": 3, "action": "<script>", "frames": [{"t": 0, "units": []}],
            }) + "\n", encoding="utf-8")
            output = root / "snapshot.html"
            regiment_center.write_snapshot(root, output)
            page = output.read_text(encoding="utf-8")
            self.assertIn("pilot", page)
            self.assertIn("trials_ready", page)
            self.assertIn("\\u003cscript\\u003e", page)
            self.assertIn("window.BATTLECORE_SNAPSHOT", page)
            self.assertIn("file:", page)


if __name__ == "__main__":
    unittest.main()
