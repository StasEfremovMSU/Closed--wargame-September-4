"""Local, read-only training dashboard for regiment policy experiments."""

import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import re
from urllib.parse import unquote, urlsplit


PAGE = Path(__file__).with_name("regiment_center.html")
RUN_ID = re.compile(r"^[A-Za-z0-9._-]{1,120}$")
BRANCH_HEAD = re.compile(
    r'^\s*\{\s*"episode"\s*:\s*([^,]+?)\s*,\s*"action"\s*:\s*("(?:\\.|[^"\\])*")\s*,\s*"frames"\s*:')


def read_runs(root):
    result = []
    for path in root.iterdir():
        if not path.is_dir() or path.is_symlink():
            continue
        report_path = path / "report.json"
        try:
            if report_path.is_symlink():
                raise OSError("report symlink is not allowed")
            report = json.loads(report_path.read_text(encoding="utf-8"))
            if not isinstance(report, dict):
                raise ValueError("report is not an object")
            report = dict(report)
        except (OSError, UnicodeError, json.JSONDecodeError, ValueError):
            report = {"status": "partial"}
        report["id"] = path.name
        report.setdefault("status", "partial")
        report.setdefault("device", "—")
        report.setdefault("seed", "—")
        report.setdefault("episodes", {})
        report.setdefault("epochs", 0)
        report.setdefault("history", [])
        report.setdefault("evaluation", {})
        report.setdefault("choices", [])
        result.append(report)
    return sorted(result, key=lambda row: row["id"], reverse=True)


def replay_path(root, run_id):
    if not RUN_ID.fullmatch(run_id) or run_id in (".", ".."):
        raise ValueError("invalid run id")
    run = root / run_id
    if run.is_symlink() or not run.is_dir() or run.resolve().parent != root.resolve():
        raise FileNotFoundError(run_id)
    path = run / "replays.jsonl"
    if path.is_symlink():
        raise ValueError("replay symlink is not allowed")
    return path


def read_replay_index(root, run_id):
    path = replay_path(root, run_id)
    rows = []
    try:
        with path.open(encoding="utf-8") as stream:
            for line in stream:
                try:
                    match = BRANCH_HEAD.match(line)
                    if match:
                        rows.append({"episode": json.loads(match.group(1)),
                                     "action": json.loads(match.group(2))})
                except (json.JSONDecodeError, ValueError):
                    continue
    except FileNotFoundError:
        pass
    return rows


def read_replays(root, run_id, episode=None):
    path = replay_path(root, run_id)
    rows = []
    try:
        with path.open(encoding="utf-8") as stream:
            for line in stream:
                try:
                    match = BRANCH_HEAD.match(line)
                    if episode is not None and (not match or str(json.loads(match.group(1))) != str(episode)):
                        continue
                    item = json.loads(line)
                    if isinstance(item, dict) and isinstance(item.get("frames"), list):
                        rows.append(item)
                except (json.JSONDecodeError, ValueError):
                    continue
    except FileNotFoundError:
        pass
    return rows


def write_snapshot(root, destination):
    root = Path(root).resolve()
    destination = Path(destination)
    payload = {"runs": read_runs(root), "replays": {}}
    for run in payload["runs"]:
        payload["replays"][run["id"]] = read_replays(root, run["id"])
    encoded = json.dumps(payload, ensure_ascii=False, separators=(",", ":"))
    encoded = (encoded.replace("<", "\\u003c").replace(">", "\\u003e").replace("&", "\\u0026")
               .replace("\u2028", "\\u2028").replace("\u2029", "\\u2029"))
    page = PAGE.read_text(encoding="utf-8")
    head_end = page.lower().rfind("</head>")
    if head_end < 0:
        raise ValueError("dashboard HTML has no </head> marker")
    page = (page[:head_end] + f"<script>window.BATTLECORE_SNAPSHOT={encoded};</script>\n"
            + page[head_end:])
    temporary = destination.with_name(destination.name + ".tmp")
    temporary.write_text(page, encoding="utf-8", newline="\n")
    temporary.replace(destination)
    return destination


def make_server(root, port):
    root = Path(root).resolve()

    class Handler(BaseHTTPRequestHandler):
        server_version = "RegimentCenter/1.0"

        def send_json(self, value, status=200):
            body = json.dumps(value, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
            self.send_response(status)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            route = unquote(urlsplit(self.path).path)
            if route == "/" or route == "/center.html":
                try:
                    body = PAGE.read_bytes()
                except OSError:
                    self.send_error(500, "Dashboard page unavailable")
                    return
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
            elif route == "/api/runs":
                self.send_json(read_runs(root))
            elif route.startswith("/api/runs/") and route.endswith("/replays"):
                run_id = route[len("/api/runs/"):-len("/replays")].strip("/")
                try:
                    query = dict(part.split("=", 1) for part in urlsplit(self.path).query.split("&") if "=" in part)
                    episode = query.get("episode")
                    self.send_json(read_replays(root, run_id, episode))
                except ValueError:
                    self.send_json({"error": "invalid run id"}, 400)
                except FileNotFoundError:
                    self.send_json({"error": "run not found"}, 404)
            elif route.startswith("/api/runs/") and route.endswith("/episodes"):
                run_id = route[len("/api/runs/"):-len("/episodes")].strip("/")
                try:
                    self.send_json(read_replay_index(root, run_id))
                except ValueError:
                    self.send_json({"error": "invalid run id"}, 400)
                except FileNotFoundError:
                    self.send_json({"error": "run not found"}, 404)
            else:
                self.send_error(404)

        def log_message(self, fmt, *args):
            pass

    return ThreadingHTTPServer(("127.0.0.1", port), Handler)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", required=True, type=Path, help="directory containing run subdirectories")
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--snapshot", type=Path, help="write a portable offline HTML snapshot")
    args = parser.parse_args()
    if not args.root.is_dir():
        parser.error("--root must be an existing directory")
    if not 0 <= args.port <= 65535:
        parser.error("--port must be between 0 and 65535")
    if args.snapshot:
        destination = write_snapshot(args.root, args.snapshot)
        print(f"Offline snapshot: {destination}")
        return
    server = make_server(args.root, args.port)
    print(f"Regiment Center: http://127.0.0.1:{server.server_port}/")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


if __name__ == "__main__":
    main()
