"""Build a self-contained HTML campaign report from training and duel outputs."""

import argparse
from collections import Counter
import csv
from dataclasses import dataclass
from html import escape
from itertools import combinations
import json
from math import isfinite
from pathlib import Path
from statistics import mean
from string import Template
import sys


MODELS = {
    "A": "Прежняя награда",
    "B": "Приоритет боя",
    "C": "Поставленная задача",
    "D": "Командная награда",
    "fsm": "Скриптовый FSM полка",
}
MISSIONS = {
    "attack": "Атака", "defend": "Оборона", "support": "Поддержка",
    "withdraw": "Отход", "reserve": "Резерв",
}
ACTIONS = {
    "fsm": "Решение FSM", "hold": "Удержание позиции", "attack": "Атака",
    "flank": "Обход", "withdraw": "Отход",
}
MATCH_METRICS = {
    "mission": ("Оценка задачи", 3),
    "utility": ("Прежняя награда", 3),
    "alive": ("Бойцы в строю", 1),
    "switches": ("Смены решения", 1),
}
HISTORY_COLORS = {"A": "#dabb82", "B": "#7cd3dc", "C": "#e9a1a0", "D": "#bba5f3"}
OUTCOMES = ("wins", "losses", "unresolved", "draws", "timeouts", "unclassified")
TIMER_CAPS = (6, 30)
TIMER_SECONDS = (180, 300, 600, 900)
TIMER_OUTCOMES = ("wins", "losses", "draws", "timeouts")
ACTIVITY_COUNTS = ("running", "quiet", "quiet_bilateral_direct_contact", "quiet_all_panicking")
ROUT_STUDY_SECONDS = (180, 300, 600)
ROUT_VARIANTS = {
    "legacy": "Прежние правила",
    "bounded": "Границы поля",
    "recovery": "Границы и восстановление атаки",
    "combined": "Границы, восстановление и разгром через 15 с",
}
ROUT_REASONS = {
    "elimination": "victory", "draw": "draw", "rout": "victory",
    "double_rout": "draw", "timeout": "timeout",
}
ROUT_STUDY_COUNTS = (*TIMER_OUTCOMES, "rout", "double_rout", "rout_resolved", "quiet",
                     "legacy_quiet_with_attacks")


@dataclass(frozen=True)
class Bout:
    episode: int
    mission: str
    outcome: str
    first: dict
    second: dict


def read_bouts(folder, first, second, reversed_sides=False):
    left, right = (second, first) if reversed_sides else (first, second)
    path = folder / f"{left}-{right}" / "duels.csv"
    if not path.is_file():
        return {}
    bouts = {}
    required = {"episode", "mission", "winner"} | {
        f"{side}_{metric}" for side in ("left", "right") for metric in MATCH_METRICS
    }
    with path.open(newline="", encoding="utf-8-sig") as stream:
        reader = csv.DictReader(stream, strict=True)
        headers = reader.fieldnames or []
        if not required.issubset(headers) or len(headers) != len(set(headers)):
            raise ValueError(f"{path}: missing or duplicate CSV columns")
        for row in reader:
            try:
                if None in row or None in row.values():
                    raise ValueError("CSV row length differs from the header")
                episode = int(row["episode"])
                if episode < 0 or episode in bouts:
                    raise ValueError("duplicate or negative episode number")
                winner = int(row["winner"])
                if winner not in (-1, 0, 1):
                    raise ValueError("winner must be -1, 0 or 1")
                if not row["mission"].strip():
                    raise ValueError("mission is empty")

                sides = []
                for side in ("left", "right"):
                    values = {metric: float(row[f"{side}_{metric}"]) for metric in MATCH_METRICS}
                    if not all(isfinite(value) for value in values.values()):
                        raise ValueError("duel metrics must be finite")
                    if any(values[key] < 0 or not values[key].is_integer() for key in ("alive", "switches")):
                        raise ValueError("living counts and switches must be nonnegative integers")
                    sides.append(values)

                if winner != -1:
                    outcome = "wins" if winner == int(reversed_sides) else "losses"
                else:
                    status = row.get("outcome", "").strip().lower()
                    outcome = {
                        "draw": "draws", "timeout": "timeouts", "running": "timeouts",
                        "timed_out": "timeouts",
                    }.get(status, "unclassified")

                first_side = int(reversed_sides)
                bouts[episode] = Bout(episode, row["mission"], outcome,
                                      sides[first_side], sides[1 - first_side])
            except ValueError as error:
                raise ValueError(f"{path}:{reader.line_num}: {error}") from error
    return bouts


def outcome_counts(bouts):
    counts = dict.fromkeys(OUTCOMES, 0)
    for bout in bouts:
        counts[bout.outcome] += 1
        counts["unresolved"] += bout.outcome in ("draws", "timeouts", "unclassified")
    return {"bouts": len(bouts), **counts}


def averages(bouts):
    return {
        label: {
            metric: mean(getattr(bout, label)[metric] for bout in bouts) if bouts else None
            for metric in MATCH_METRICS
        }
        for label in ("first", "second")
    }


def summarize_duels(folder):
    pairs = []
    for first, second in [*combinations(MODELS, 2), ("fsm", "fsm")]:
        forward = read_bouts(folder, first, second)
        reverse = read_bouts(folder, first, second, reversed_sides=True) if first != second else {}
        bouts = [*forward.values(), *reverse.values()]
        if not bouts:
            continue
        matched = sorted(forward.keys() & reverse.keys())
        for episode in matched:
            if forward[episode].mission != reverse[episode].mission:
                raise ValueError(f"{first}-{second}: mission differs across sides for episode {episode}")
        paired_bouts = [bout for episode in matched for bout in (forward[episode], reverse[episode])]
        paired_averages = averages(paired_bouts)
        by_mission = {}
        for mission in sorted({bout.mission for bout in bouts}):
            mission_bouts = [bout for bout in bouts if bout.mission == mission]
            by_mission[mission] = {**outcome_counts(mission_bouts), "averages": averages(mission_bouts)}
        pairs.append({
            "first": first,
            "second": second,
            **outcome_counts(bouts),
            "first_left": outcome_counts(list(forward.values())),
            "first_right": outcome_counts(list(reverse.values())),
            "averages": averages(bouts),
            "paired": {
                "episodes": len(matched),
                "only_first_left": len(forward) - len(matched),
                "only_first_right": len(reverse) - len(matched),
                **outcome_counts(paired_bouts),
                "sweeps": sum(forward[e].outcome == reverse[e].outcome == "wins" for e in matched),
                "swept": sum(forward[e].outcome == reverse[e].outcome == "losses" for e in matched),
                "split": sum({forward[e].outcome, reverse[e].outcome} == {"wins", "losses"} for e in matched),
                "episodes_with_unresolved_bout": sum(
                    any(bout.outcome not in ("wins", "losses") for bout in (forward[e], reverse[e]))
                    for e in matched
                ),
                "averages": paired_averages,
                "mean_deltas": {
                    metric: paired_averages["first"][metric] - paired_averages["second"][metric]
                    if paired_bouts else None
                    for metric in MATCH_METRICS
                },
            },
            "missions": by_mission,
        })
    return {
        "bouts": sum(pair["bouts"] for pair in pairs),
        "paired_episodes": sum(pair["paired"]["episodes"] for pair in pairs),
        "pairs": pairs,
    }


def compare_checkpoints(early, final):
    comparison = []
    for model in HISTORY_COLORS:
        stages = {"early": [], "final": []}
        reference = None
        for reverse in (False, True):
            orientation = f"fsm-{model}" if reverse else f"{model}-fsm"
            for stage, folder in (("early", early), ("final", final)):
                bouts = read_bouts(folder, model, "fsm", reversed_sides=reverse)
                if not bouts:
                    raise ValueError(f"{folder / orientation}: comparison needs at least one recorded bout")
                episode_missions = {episode: bout.mission for episode, bout in bouts.items()}
                if reference is None:
                    reference = episode_missions
                elif episode_missions != reference:
                    raise ValueError(f"{folder / orientation}: comparison requires identical episode numbers and missions")
                stages[stage].extend(bouts.values())

        row = {"model": model, "episodes": len(reference)}
        for stage, bouts in stages.items():
            means = averages(bouts)
            row[stage] = {
                **outcome_counts(bouts),
                "mean_mission_score": means["first"]["mission"],
                "mean_fsm_mission_score": means["second"]["mission"],
                "mean_survivor_delta": mean(bout.first["alive"] - bout.second["alive"] for bout in bouts),
            }
        comparison.append(row)
    return comparison


@dataclass(frozen=True)
class TimerCheckpoint:
    outcome: str
    survivors: tuple[int, int]
    switches: tuple[int, int]


def read_timer_checkpoints(path, model_side, cap, checkpoint_seconds=TIMER_SECONDS):
    results = {}
    metric_fields = {f"{side}_{metric}" for side in ("left", "right") for metric in ("alive", "switches")}
    required = {"episode", "mission", "seconds", "winner", "outcome"} | metric_fields
    with path.open(newline="", encoding="utf-8-sig") as stream:
        reader = csv.DictReader(stream, strict=True)
        headers = reader.fieldnames or []
        if not required.issubset(headers) or len(headers) != len(set(headers)):
            raise ValueError(f"{path}: missing or duplicate CSV columns")
        for row in reader:
            try:
                if None in row or None in row.values():
                    raise ValueError("CSV row length differs from the header")
                episode, seconds, winner = (int(row[key]) for key in ("episode", "seconds", "winner"))
                mission = row["mission"]
                if episode < 0 or not mission.strip():
                    raise ValueError("expected a nonnegative episode number and a mission")
                if seconds not in checkpoint_seconds:
                    raise ValueError("unexpected checkpoint time")
                survivors = tuple(int(row[f"{side}_alive"]) for side in ("left", "right"))
                switches = tuple(int(row[f"{side}_switches"]) for side in ("left", "right"))
                if any(count < 0 for count in survivors):
                    raise ValueError("living counts must be nonnegative integers")
                if any(not 0 <= count <= cap for count in switches):
                    raise ValueError(f"switch counts must be between 0 and {cap}")
                status = row["outcome"].strip().lower()
                if status == "victory" and winner in (0, 1):
                    outcome = "wins" if winner == model_side else "losses"
                elif winner == -1 and status == "draw":
                    outcome = "draws"
                elif winner == -1 and status in ("timeout", "running", "timed_out"):
                    outcome = "timeouts"
                else:
                    raise ValueError("inconsistent winner and outcome")
                episode_rows = results.setdefault((episode, mission), {})
                if seconds in episode_rows:
                    raise ValueError("duplicate checkpoint")
                episode_rows[seconds] = TimerCheckpoint(outcome, survivors, switches)
            except ValueError as error:
                raise ValueError(f"{path}:{reader.line_num}: {error}") from error
    if not results or len({episode for episode, _ in results}) != len(results):
        raise ValueError(f"{path}: expected at least one episode and one mission per episode")
    for (episode, _), checkpoints in results.items():
        if checkpoints.keys() != set(checkpoint_seconds):
            raise ValueError(f"{path}: incomplete checkpoints for episode {episode}")
        previous = None
        for seconds in checkpoint_seconds:
            current = checkpoints[seconds]
            where = f"{path}: episode {episode} at {seconds} seconds"
            if previous is not None:
                if previous.outcome != "timeouts" and current != previous:
                    raise ValueError(f"{where}: resolved outcome, survivors or switches changed")
                if any(new < old for new, old in zip(current.switches, previous.switches)):
                    raise ValueError(f"{where}: switch counts decreased")
            previous = current
    return results


@dataclass(frozen=True)
class ActivityCheckpoint:
    events: tuple[int, int, int]
    bilateral_direct_contact: bool
    all_panicking_on_one_side: bool


def read_activity(path, episodes):
    results = {}
    event_fields = ("attacks_launched", "hits", "deaths")
    required = {
        "episode", "mission", "seconds", *event_fields,
        "last_attack_seconds", "last_death_seconds", "nearest_opposition_m",
    } | {f"{side}_{metric}" for side in ("left", "right")
         for metric in ("alive", "panicking_alive", "regiments_with_direct_enemy")}
    with path.open(newline="", encoding="utf-8-sig") as stream:
        reader = csv.DictReader(stream, strict=True)
        headers = reader.fieldnames or []
        if not required.issubset(headers) or len(headers) != len(set(headers)):
            raise ValueError(f"{path}: missing or duplicate CSV columns")
        for row in reader:
            try:
                if None in row or None in row.values():
                    raise ValueError("CSV row length differs from the header")
                episode = int(row["episode"]), row["mission"]
                seconds = int(row["seconds"])
                if episode not in episodes or seconds not in episodes[episode]:
                    raise ValueError("episode, mission or time does not match the timer checkpoints")
                key = episode, seconds
                if key in results:
                    raise ValueError("duplicate checkpoint")
                events = tuple(int(row[field]) for field in event_fields)
                survivors = tuple(int(row[f"{side}_alive"]) for side in ("left", "right"))
                if survivors != episodes[episode][seconds].survivors:
                    raise ValueError("survivors do not match the timer checkpoint")
                panic = tuple(int(row[f"{side}_panicking_alive"]) for side in ("left", "right"))
                direct = tuple(int(row[f"{side}_regiments_with_direct_enemy"]) for side in ("left", "right"))
                if any(value < 0 for value in (*events, *direct)):
                    raise ValueError("event and direct-contact counts must be nonnegative")
                if any(not 0 <= panicked <= alive for panicked, alive in zip(panic, survivors)):
                    raise ValueError("panicking fighter counts must be between zero and the survivor count")
                results[key] = ActivityCheckpoint(
                    events, all(count > 0 for count in direct),
                    any(panicked == alive and alive > 0 for panicked, alive in zip(panic, survivors)),
                )
            except ValueError as error:
                raise ValueError(f"{path}:{reader.line_num}: {error}") from error

    return results


def activity_intervals(path, episodes, checkpoint_seconds):
    results = read_activity(path, episodes)
    for episode, checkpoints in episodes.items():
        terminal = False
        for seconds in checkpoint_seconds:
            row = results.get((episode, seconds))
            where = f"{path}: episode {episode[0]} at {seconds} seconds"
            if terminal:
                if row and any(row.events):
                    raise ValueError(f"{where}: activity recorded after a terminal checkpoint")
                continue
            if row is None:
                raise ValueError(f"{where}: missing activity checkpoint")
            terminal = checkpoints[seconds].outcome != "timeouts"
            yield episode, seconds, row, terminal


def summarize_activity(path, episodes):
    counts = {seconds: Counter() for seconds in TIMER_SECONDS}
    for _, seconds, row, terminal in activity_intervals(path, episodes, TIMER_SECONDS):
        if not terminal:
            counts[seconds]["running"] += 1
            if row.events[0] == 0:
                counts[seconds]["quiet"] += 1
                counts[seconds]["quiet_bilateral_direct_contact"] += row.bilateral_direct_contact
                counts[seconds]["quiet_all_panicking"] += row.all_panicking_on_one_side
    return counts


def summarize_timer_experiment(folder, activity_folder):
    reference = None
    counts = {cap: {seconds: Counter() for seconds in TIMER_SECONDS} for cap in TIMER_CAPS}
    activity = {cap: {seconds: Counter() for seconds in TIMER_SECONDS} for cap in TIMER_CAPS}
    for cap in TIMER_CAPS:
        for model_side, orientation in enumerate(("D-fsm", "fsm-D")):
            path = folder / str(cap) / orientation / "checkpoints.csv"
            episodes = read_timer_checkpoints(path, model_side, cap)
            if reference is None:
                reference = episodes.keys()
            elif episodes.keys() != reference:
                raise ValueError(f"{path}: expected identical episode numbers and missions")
            for checkpoints in episodes.values():
                for seconds, checkpoint in checkpoints.items():
                    counts[cap][seconds][checkpoint.outcome] += 1
            if activity_folder:
                activity_path = activity_folder / str(cap) / orientation / "activity.csv"
                for seconds, interval in summarize_activity(activity_path, episodes).items():
                    activity[cap][seconds].update(interval)
    timers = {
        "paired_episodes_per_cap": len(reference),
        "checkpoints": [
            {"seconds": seconds, "caps": {
                str(cap): {key: counts[cap][seconds][key] for key in TIMER_OUTCOMES}
                for cap in TIMER_CAPS
            }}
            for seconds in TIMER_SECONDS
        ],
    }
    summary = {"timers": timers}
    if activity_folder:
        summary["activity"] = {
            "intervals": [
                {"start_seconds": start, "end_seconds": end, "caps": {
                    str(cap): {key: activity[cap][end][key] for key in ACTIVITY_COUNTS}
                    for cap in TIMER_CAPS
                }}
                for start, end in zip((0, *TIMER_SECONDS[:-1]), TIMER_SECONDS)
            ],
        }
    return summary


def read_rout_resolutions(path, episodes, model_side, variant):
    results = {}
    required = {"episode", "mission", "elapsed_seconds", "outcome", "winner", "reason", "recoveries"}
    finish = ROUT_STUDY_SECONDS[-1]
    with path.open(newline="", encoding="utf-8-sig") as stream:
        reader = csv.DictReader(stream, strict=True)
        headers = reader.fieldnames or []
        if not required.issubset(headers) or len(headers) != len(set(headers)):
            raise ValueError(f"{path}: missing or duplicate CSV columns")
        for row in reader:
            try:
                if None in row or None in row.values():
                    raise ValueError("CSV row length differs from the header")
                episode = int(row["episode"]), row["mission"]
                if episode not in episodes or episode in results:
                    raise ValueError("unexpected or duplicate episode or mission")
                elapsed = float(row["elapsed_seconds"])
                reason, outcome = row["reason"], row["outcome"]
                winner, recoveries = int(row["winner"]), int(row["recoveries"])
                if not 0 <= elapsed <= finish or (reason == "timeout" and elapsed != finish):
                    raise ValueError("invalid resolution time")
                if ROUT_REASONS.get(reason) != outcome:
                    raise ValueError("inconsistent resolution reason and outcome")
                if reason in ("rout", "double_rout") and (variant != "combined" or elapsed < 15):
                    raise ValueError("rout requires the combined rules and at least 15 seconds")
                if recoveries < 0 or (variant == "bounded" and recoveries):
                    raise ValueError("invalid recovery count")
                if outcome == "victory" and winner in (0, 1):
                    terminal_outcome = "wins" if winner == model_side else "losses"
                elif outcome in ("draw", "timeout") and winner == -1:
                    terminal_outcome = "draws" if outcome == "draw" else "timeouts"
                else:
                    raise ValueError("inconsistent resolution winner and outcome")
                for seconds, checkpoint in episodes[episode].items():
                    expected = terminal_outcome if seconds >= elapsed else "timeouts"
                    if checkpoint.outcome != expected:
                        raise ValueError(f"resolution does not match checkpoint at {seconds} seconds")
                results[episode] = reason
            except ValueError as error:
                raise ValueError(f"{path}:{reader.line_num}: {error}") from error
    if results.keys() != episodes.keys():
        raise ValueError(f"{path}: missing resolutions for one or more episodes")
    return results


def summarize_rout_study(root):
    reference = None
    legacy_quiet = {}
    counts = {variant: Counter() for variant in ROUT_VARIANTS}
    start, finish = ROUT_STUDY_SECONDS[-2:]
    for variant, variant_counts in counts.items():
        for model_side, orientation in enumerate(("D-fsm", "fsm-D")):
            folder = root / variant / orientation
            path = folder / "checkpoints.csv"
            episodes = read_timer_checkpoints(path, model_side, 30, ROUT_STUDY_SECONDS)
            if reference is None:
                reference = episodes.keys()
            elif episodes.keys() != reference:
                raise ValueError(f"{path}: expected identical episode numbers and missions")
            for checkpoints in episodes.values():
                variant_counts[checkpoints[finish].outcome] += 1
            if variant != "legacy":
                resolutions = read_rout_resolutions(folder / "resolution.csv", episodes, model_side, variant)
                for reason in resolutions.values():
                    if reason in ("rout", "double_rout"):
                        variant_counts[reason] += 1
                        variant_counts["rout_resolved"] += 1
            baseline = legacy_quiet.setdefault(orientation, set())
            for episode, seconds, row, terminal in activity_intervals(
                folder / "activity.csv", episodes, ROUT_STUDY_SECONDS,
            ):
                if seconds != finish:
                    continue
                if not terminal and row.events[0] == 0:
                    variant_counts["quiet"] += 1
                    if variant == "legacy":
                        baseline.add(episode)
                if episode in baseline and row.events[0] > 0:
                    variant_counts["legacy_quiet_with_attacks"] += 1
    return {
        "seconds": finish, "activity_start_seconds": start, "paired_episodes": len(reference),
        "legacy_quiet_timeouts": sum(map(len, legacy_quiet.values())),
        "variants": {variant: {key: totals[key] for key in ROUT_STUDY_COUNTS}
                     for variant, totals in counts.items()},
    }


def number(value, digits=0, signed=False):
    if value is None:
        return "—"
    if signed and value != 0:
        pattern = f"+,.{digits}f"
    else:
        pattern = f",.{digits}f"
    return format(value, pattern).replace(",", " ").replace(".", ",").replace("-", "−")


def text(value):
    return escape(str(value)) if value is not None else "—"


def label(name):
    return "FSM" if name == "fsm" else name


def table(table_id, headings, rows, caption=None):
    columns = "".join(f'<th scope="col">{text(heading)}</th>' for heading in headings)
    caption_markup = f"<caption>{text(caption)}</caption>" if caption else ""
    body = []
    for row in rows:
        first, *rest = row
        cells = "".join(f"<td>{text(value)}</td>" for value in rest)
        body.append(f'<tr><th scope="row">{text(first)}</th>{cells}</tr>')
    return (
        '<div class="table-wrap" tabindex="0" role="region" aria-label="'
        + text(caption or headings[0]) + '"><table id="' + table_id + '">'
        + caption_markup + f"<thead><tr>{columns}</tr></thead><tbody>"
        + "".join(body) + "</tbody></table></div>"
    )


def holdout_row(name, metrics):
    return [
        name, number(metrics.get("count")), number(metrics.get("mission_score"), 3),
        number(metrics.get("baseline_mission_score"), 3), number(metrics.get("d_gain"), 3, signed=True),
        number(metrics.get("objective_gain"), 3, signed=True), number(metrics.get("own_alive"), 1),
        number(metrics.get("baseline_own_alive"), 1), number(metrics.get("enemy_alive"), 1),
        number(metrics.get("baseline_enemy_alive"), 1),
    ]


def holdout_content(report):
    headings = (
        "Модель", "Эпизоды", "Задача · модель", "Задача · FSM", "Δ общая D", "Δ своя награда",
        "Свои · модель", "Свои · FSM", "Противник · модель", "Противник · FSM",
    )
    tests = {
        name: data["test"] for name, data in report["models"].items()
        if name in HISTORY_COLORS and data.get("test")
    }
    if not tests:
        return '<p class="empty">Оценка на отложенных эпизодах ещё не записана.</p>'
    content = [table("holdout", headings, [holdout_row(name, tests[name]) for name in sorted(tests)],
                     "Результаты по всем задачам")]
    missions = sorted({mission for metrics in tests.values() for mission in metrics.get("missions", {})})
    for mission in missions:
        selected = [(name, metrics["missions"][mission])
                    for name, metrics in sorted(tests.items()) if mission in metrics.get("missions", {})]
        content.append(
            f'<details class="fold"><summary>{text(MISSIONS.get(mission, mission))}</summary>'
            + table(f"mission-{len(content)}", headings,
                    [holdout_row(name, metrics) for name, metrics in selected],
                    "Отложенные эпизоды задачи")
            + actions_table(selected, f"mission-{len(content)}-actions") + "</details>"
        )
    content.append(
        '<details class="fold"><summary>Выбранные действия по всем задачам</summary>'
        + actions_table(sorted(tests.items()), "holdout-actions") + "</details>"
    )
    return "\n".join(content)


def actions_table(models, table_id):
    keys = list(ACTIONS)
    keys.extend(sorted({key for _, metrics in models for side in ("actions", "baseline_actions")
                        for key in metrics.get(side, {})} - ACTIONS.keys()))
    rows = []
    for name, metrics in models:
        for side, source in (("модель", "actions"), ("ветвь FSM", "baseline_actions")):
            counts = metrics.get(source)
            rows.append([f"{name} · {side}", *(number(counts.get(key, 0) if counts else None) for key in keys)])
    return table(table_id, ["Решение", *(ACTIONS.get(key, key) for key in keys)], rows,
                 "Сколько раз выбрано действие")


def checkpoint_content(report):
    rows = []
    for name in HISTORY_COLORS:
        result = report["models"].get(name, {})
        validation = result.get("best_validation") or {}
        step = result.get("best_step")
        entry = next((point for point in report["history"] if point["steps_per_model"] == step), {})
        rows.append([
            name, MODELS[name], number(step), number(entry.get("elapsed_seconds"), 1),
            number(validation.get("count")), number(validation.get("d_gain"), 3, signed=True),
            number(validation.get("objective_gain"), 3, signed=True),
        ])
    return table("checkpoints", ["Модель", "Цель обучения", "Шаг", "Секунды", "Эпизоды",
                                 "Δ общая D", "Δ своя награда"], rows, "Выбранные контрольные точки")


def chart_content(history):
    points = sorted(history, key=lambda point: point["elapsed_seconds"])
    if not points or not any(name in p["models"] for p in points for name in HISTORY_COLORS):
        return '<p class="empty">История проверок ещё не записана.</p>'
    values = [point["models"][name]["d_gain"] for point in points
              for name in HISTORY_COLORS if name in point["models"]]
    maximum = max(0.0, *values)
    minimum = min(0.0, *values)
    if maximum == minimum:
        maximum, minimum = .01, -.01
    end = max(.001, points[-1]["elapsed_seconds"])

    def x(elapsed):
        return 84 + 714 * elapsed / end

    def y(value):
        return 26 + 197 * (maximum - value) / (maximum - minimum)

    grid = []
    for index in range(5):
        value = minimum + (maximum - minimum) * index / 4
        yy = f"{y(value):.2f}"
        grid.append(f'<line x1="84" y1="{yy}" x2="798" y2="{yy}"/>'
                    f'<text x="74" y="{yy}" dy=".35em" text-anchor="end">{number(value, 3)}</text>')
    for index in range(5):
        elapsed = end * index / 4
        xx = f"{x(elapsed):.2f}"
        grid.append(f'<line x1="{xx}" y1="26" x2="{xx}" y2="223"/>'
                    f'<text x="{xx}" y="245" text-anchor="middle">{number(elapsed, 1)}</text>')
    paths = []
    controls = []
    for name, color in HISTORY_COLORS.items():
        series = [(x(p["elapsed_seconds"]), y(p["models"][name]["d_gain"]))
                  for p in points if name in p["models"]]
        if series:
            path = " ".join(f"{px:.2f},{py:.2f}" for px, py in series)
            last_x, last_y = series[-1]
            paths.append(
                f'<g id="series-{name}" stroke="{color}" fill="{color}">'
                f'<polyline points="{path}" fill="none" stroke-width="2.5"></polyline>'
                f'<circle cx="{last_x:.2f}" cy="{last_y:.2f}" r="3.5"></circle></g>'
            )
            controls.append(
                f'<label style="--series:{color}"><input type="checkbox" data-series="series-{name}" checked>'
                f'{name} <span>{MODELS[name]}</span></label>'
            )
    rows = [
        [number(p["elapsed_seconds"], 1), number(p["steps_per_model"]),
         *(number(p["models"].get(name, {}).get("d_gain"), 4, signed=True) for name in HISTORY_COLORS)]
        for p in points
    ]
    return (
        '<div class="figure-scroll"><svg class="chart" viewBox="0 0 840 265" role="img" '
        'aria-label="Прирост общей оценки D по времени от начала обучения">'
        + "".join(grid) + f'<line class="zero" x1="84" x2="798" y1="{y(0):.2f}" y2="{y(0):.2f}"/>'
        + "".join(paths)
        + '<text x="821" y="245" text-anchor="end">с</text></svg></div>'
        + '<div class="legend" aria-label="Ряды графика">' + "".join(controls) + "</div>"
        + '<details class="fold"><summary>Значения графика</summary>'
        + table("history-values", ["Секунды", "Шаг", *HISTORY_COLORS], rows, "История общей оценки D")
        + "</details>"
    )


def pair_title(pair):
    return f'{label(pair["first"])} — {label(pair["second"])}'


def tournament_content(summary):
    pairs = summary["pairs"]
    if not pairs:
        return '<p class="empty">Файлы с результатами боёв пока отсутствуют.</p>'
    count_keys = ("bouts", "wins", "losses", "unresolved")
    rows = [[pair_title(pair), *(number(pair[key]) for key in count_keys),
             number(pair["paired"]["episodes"])] for pair in pairs]
    blocks = [table("tournament", ["Пара", "Боёв", "Побед", "Поражений", "Без победителя", "Парных эпизодов"],
                    rows, "Итоги с точки зрения первой стороны")]
    selectors = ['<option value="">Все пары</option>']
    details = []
    for pair in pairs:
        first = label(pair["first"])
        second = label(pair["second"])
        pair_id = f'pair-{pair["first"]}-{pair["second"]}'
        selectors.append(f'<option value="{pair_id}">{pair_title(pair)}</option>')
        orientation = [
            [f"{first} слева", *(number(pair["first_left"][key]) for key in count_keys)],
            [f"{first} справа", *(number(pair["first_right"][key]) for key in count_keys)],
        ]
        if first == second:
            orientation = orientation[:1]
        breakdown = table(pair_id, ["Сторона", "Боёв", "Побед", "Поражений", "Без победителя"],
                          orientation, "Обе расстановки")
        means = [
            [title, number(pair["averages"]["first"][metric], digits),
             number(pair["averages"]["second"][metric], digits),
             number(pair["paired"]["mean_deltas"][metric], digits, signed=True)]
            for metric, (title, digits) in MATCH_METRICS.items()
        ]
        breakdown += table(pair_id + "-averages", ["Среднее за бой", first, second, "Δ в парных эпизодах"],
                           means, "Оценки, бойцы и смены решений")
        by_mission = [
            [MISSIONS.get(mission, mission), *(number(data[key]) for key in (*count_keys, "draws", "timeouts")),
             number(data["averages"]["first"]["mission"], 3),
             number(data["averages"]["second"]["mission"], 3)]
            for mission, data in pair["missions"].items()
        ]
        breakdown += table(pair_id + "-missions", ["Задача", "Боёв", "Побед", "Поражений",
                                                   "Без победителя", "Ничьих", "Лимит времени",
                                                   f"Оценка · {first}", f"Оценка · {second}"],
                           by_mission, "Исходы по задачам")
        if pair["unresolved"]:
            breakdown += (
                f'<p class="note">Без победителя · ничьи {number(pair["draws"])} · '
                f'истёк лимит {number(pair["timeouts"])} · '
                f'причина не записана {number(pair["unclassified"])}.</p>'
            )
        if first != second:
            paired = pair["paired"]
            breakdown += (
                '<p class="note">Парные эпизоды · '
                f'{number(paired["episodes"])} с обеими расстановками, '
                f'{number(paired["only_first_left"])} только слева и '
                f'{number(paired["only_first_right"])} только справа.</p>'
            )
            if paired["episodes"]:
                breakdown += (
                    f'<p class="note">Победы в обеих расстановках · {first} {number(paired["sweeps"])} · '
                    f'{second} {number(paired["swept"])} · по одной победе {number(paired["split"])} · '
                    f'с боем без победителя {number(paired["episodes_with_unresolved_bout"])}.</p>'
                )
        details.append(
            f'<details class="fold" data-pair="{pair_id}"><summary>{pair_title(pair)}</summary>'
            + breakdown + "</details>"
        )
    blocks.append(
        '<div class="filter"><label for="pair-filter">Разбор пары</label> '
        '<select id="pair-filter">' + "".join(selectors) + "</select></div>"
    )
    blocks.extend(details)
    return "\n".join(blocks)


def checkpoint_comparison_content(comparison, early_label, final_label):
    if not comparison:
        return ""
    rows = []
    for model in comparison:
        row = [model["model"], number(model["episodes"])]
        for stage in ("early", "final"):
            result = model[stage]
            outcomes = " / ".join(number(result[key]) for key in ("wins", "losses", "unresolved"))
            scores = " / ".join(number(result[key], 3) for key in ("mean_mission_score", "mean_fsm_mission_score"))
            row.extend([outcomes, scores, number(result["mean_survivor_delta"], 1, signed=True)])
        rows.append(row)
    headings = ["Модель", "Парных эпизодов"]
    for time_label in (early_label, final_label):
        headings.extend(f"{time_label} · {metric}" for metric in ("исходы", "балл", "Δ бойцов"))
    return (
        '<section class="panel" id="checkpoint-comparison-panel" aria-labelledby="checkpoint-comparison-title">'
        '<h2 id="checkpoint-comparison-title">Сравнение контрольных точек обучения</h2>'
        f'<p>Для каждой модели сравниваются лучшие контрольные точки по итогам '
        f'промежуточного этапа ({early_label}) и всего обучения ({final_label}). '
        'Обе версии играют против скриптового FSM на тех же эпизодах, '
        'по два боя со сменой сторон.</p>'
        + table("checkpoint-comparison", headings, rows, "Сравнение с FSM по обеим расстановкам")
        + '<p class="note">Исходы показаны как победы / поражения / бои без победителя. '
        'Балл задачи приведён для модели / FSM. Δ бойцов — среднее число живых бойцов '
        'армии модели минус число живых бойцов армии FSM к концу боя.</p>'
        '<p class="note">Бои промежуточной контрольной точки показаны только здесь.</p></section>'
    )


def timers_content(timers):
    if not timers:
        return ""
    rows = []
    for checkpoint in timers["checkpoints"]:
        rows.append([number(checkpoint["seconds"]), *(
            " / ".join(number(checkpoint["caps"][str(cap)][key]) for key in TIMER_OUTCOMES)
            for cap in TIMER_CAPS
        )])
    return (
        '<section class="panel" id="timers-panel" aria-labelledby="timers-title">'
        '<h2 id="timers-title">Как время боя и лимит смен влияют на исходы</h2>'
        '<p>В этом сравнении против FSM играет одна и та же сохранённая модель D из предыдущей кампании. '
        'Модели, обученные в текущей кампании, участвуют в очном турнире. Для каждого лимита разыграны '
        f'{number(timers["paired_episodes_per_cap"])} парных эпизодов с обеими расстановками. '
        'В каждой строке показано состояние боёв к указанной игровой секунде.</p>'
        + table("timers", ["Игровые секунды", "До 6 смен", "До 30 смен"], rows, "Исходы по времени и лимиту смен")
        + '<p class="note">Числа показывают победы D, победы FSM, ничьи и бои, ещё не завершённые '
        'к этой секунде. Эти испытания учитываются отдельно от очного турнира.</p></section>'
    )


def activity_content(activity):
    if not activity:
        return ""
    rows = []
    for interval in activity["intervals"]:
        rows.append([f'{interval["start_seconds"]}–{interval["end_seconds"]}', *(
            " / ".join(number(interval["caps"][str(cap)][key]) for key in ACTIVITY_COUNTS)
            for cap in TIMER_CAPS
        )])
    return (
        '<section class="panel" id="activity-panel" aria-labelledby="activity-title">'
        '<h2 id="activity-title">Активность в незавершённых боях</h2>'
        '<p>Для каждого интервала учитываются бои сохранённой модели D из предыдущей кампании '
        'против FSM, которые к его концу ещё не дали победы или ничьей. '
        'Каждый лимит включает обе расстановки.</p>'
        + table("activity", ["Интервал, игровые секунды", "До 6 смен", "До 30 смен"], rows,
                "Незавершённые бои и атаки по интервалам")
        + '<p class="note">В ячейках по порядку указаны незавершённые бои, бои без запуска атак '
        'за интервал, бои без запуска атак с прямым наблюдением противника хотя бы одним полком '
        'с каждой стороны и бои без запуска атак, где все выжившие хотя бы одной стороны в панике.</p>'
        '<p class="note">Прямое наблюдение и паника измерены на последней секунде интервала. '
        'Признаки могут совпадать в одном бою. Ноль запусков допускает попадания от более ранних атак.</p>'
        '</section>'
    )


def rout_study_content(study):
    if not study:
        return ""
    rows = []
    for variant, name in ROUT_VARIANTS.items():
        counts = study["variants"][variant]
        rows.append([name, *(number(counts[key]) for key in TIMER_OUTCOMES),
                     number(counts["rout_resolved"]), number(counts["quiet"]),
                     number(counts["legacy_quiet_with_attacks"])])
    return (
        '<section class="panel" id="rout-study-panel" aria-labelledby="rout-study-title">'
        '<h2 id="rout-study-title">Как новые правила влияют на затяжные бои</h2>'
        f'<p>Фиксированная модель D из прежнего 20-минутного обучения играет против FSM. '
        f'Для каждого набора правил использованы {number(study["paired_episodes"])} сценариев в обеих расстановках. '
        f'Исходы зафиксированы на {number(study["seconds"])}-й секунде при лимите 30 смен решения на сторону.</p>'
        + table("rout-study", ["Правила", "Победы D", "Победы FSM", "Ничьи", "Тайм-ауты", "Разгромы",
                              "Тайм-ауты без атак", "Бои с возобновлением атак"], rows,
                "Исходы и атаки с 300-й по 600-ю секунду")
        + '<p class="note">Разгромы уже входят в победы и ничьи. '
        f'Возобновление атак считалось среди {number(study["legacy_quiet_timeouts"])} боёв, '
        'которые по прежним правилам дошли до тайм-аута без атак в последние 300 секунд. '
        'В подсчёт вошли и бои, завершившиеся в этом интервале после атаки.</p></section>'
    )


def time_label(seconds):
    minutes, remainder = divmod(round(seconds), 60)
    return f"{minutes}:{remainder:02d}"


def render(report, tournament, early_seconds=None):
    template = Template(Path(__file__).with_suffix(".html").read_text(encoding="utf-8"))
    status = {"complete": "Обучение завершено", "running": "Обучение идёт", "failed": "Обучение прервано"}
    episodes = report.get("episodes", {})
    comparison = tournament.get("checkpoint_comparison")
    budget = report.get("budget_seconds")
    legacy = budget == 1200 and not {"horizon_seconds", "max_switches"} & report.keys()
    early_label = "5:30" if legacy else "Промежуточная точка"
    if early_seconds is not None:
        early_label = time_label(early_seconds)
    final_label = "Финал"
    if comparison and budget and isfinite(budget) and budget > 0:
        final_label = time_label(budget)
    training_note = (
        '<p class="note">Во второй половине пакетов обучающих примеров после первого приказа '
        'полк продолжал принимать решения по одной и той же зафиксированной политике до конца эпизода.</p>'
    ) if comparison and legacy else ""
    if tournament.get("rout_study"):
        training_note += (
            '<p class="note">Обучение в этом запуске использовало все три изменения: '
            'границы поля, восстановление атаки и разгром через 15 секунд.</p>'
        )
    return template.substitute(
        status=text(status.get(report.get("status"), report.get("status"))),
        test_count=number(episodes.get("test")),
        duels=number(tournament["bouts"]),
        duel_label="Турнирные бои · финал" if comparison else "Турнирные бои",
        comparison=checkpoint_comparison_content(comparison, early_label, final_label),
        timers=timers_content(tournament.get("timers")),
        activity=activity_content(tournament.get("activity")),
        rout_study=rout_study_content(tournament.get("rout_study")),
        training_note=training_note,
        paired=number(tournament["paired_episodes"]),
        elapsed=number(report.get("elapsed_seconds"), 1),
        holdout=holdout_content(report),
        chart=chart_content(report["history"]),
        tournament=tournament_content(tournament),
        horizon=number(report.get("horizon_seconds", 180)),
        max_switches=number(report.get("max_switches", 6)),
        checkpoints=checkpoint_content(report),
        device=text(report.get("device")),
        seed=number(report.get("seed")),
        pairs=number(report.get("training_pairs")),
        shards=number(report.get("shards")),
        budget=number(report.get("budget_seconds"), 1),
        train_count=number(episodes.get("train")),
        val_count=number(episodes.get("val")),
        steps=number(report.get("steps_per_model")),
    )


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run", required=True, type=Path, help="directory with training report.json")
    parser.add_argument("--tournament", required=True, type=Path, help="directory with matchup subdirectories")
    parser.add_argument("--out", required=True, type=Path, help="standalone HTML file to write")
    parser.add_argument("--summary", type=Path, help="optional JSON file with tournament counts and averages")
    parser.add_argument("--early", type=Path, help="directory with the intermediate model-vs-FSM matchups")
    parser.add_argument("--early-seconds", type=int, help="training time represented by --early")
    parser.add_argument("--timers", type=Path, help="directory with cap/orientation/checkpoints.csv inputs")
    parser.add_argument("--activity", type=Path, help="directory with cap/orientation/activity.csv inputs")
    parser.add_argument("--rout-study", type=Path, help="directory with variant/orientation rout-study inputs")
    args = parser.parse_args(argv)
    try:
        if args.activity and not args.timers:
            raise ValueError("--activity requires --timers")
        report_path = args.run / "report.json"
        if not args.tournament.is_dir():
            raise ValueError("--tournament must be an existing directory")
        paths = [report_path.resolve(), args.out.resolve()]
        if args.summary:
            paths.append(args.summary.resolve())
        if len(set(paths)) != len(paths):
            raise ValueError("input, HTML, and summary must use distinct paths")
        report = json.loads(report_path.read_text(encoding="utf-8-sig"))
        if args.early_seconds is not None:
            budget = report.get("budget_seconds")
            if not args.early or budget is None or not isfinite(budget) or not 0 < args.early_seconds < budget:
                raise ValueError("--early-seconds requires --early and must be positive and below the training budget")
        tournament = summarize_duels(args.tournament)
        if args.early:
            tournament["checkpoint_comparison"] = compare_checkpoints(args.early, args.tournament)
        if args.timers:
            tournament.update(summarize_timer_experiment(args.timers, args.activity))
        if args.rout_study:
            tournament["rout_study"] = summarize_rout_study(args.rout_study)
        html = render(report, tournament, args.early_seconds)
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(html, encoding="utf-8")
        if args.summary:
            args.summary.parent.mkdir(parents=True, exist_ok=True)
            args.summary.write_text(json.dumps(tournament, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    except (OSError, ValueError, TypeError, KeyError, csv.Error) as error:
        print(error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
