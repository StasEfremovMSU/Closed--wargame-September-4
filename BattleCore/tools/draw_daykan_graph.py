"""Render a Daykan topology export as a Russian, north-up map.

Usage: python draw_daykan_graph.py daykan-graph.json daykan-fortress-graph.png
Requires Pillow and either Segoe UI or DejaVu Sans with Cyrillic glyphs.
"""

import argparse
import json
import math
import os
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont


PAGE = "#151f2b"
INK = "#162632"
MUTED = "#50626e"
PAPER = "#f9f7f0"
MAP = "#f1ecdf"
GRID = "#ded8c9"
MASONRY = "#57646a"
GHOST = "#a9b0aa"
LEADER = "#69887f"
ROAD = "#dbcca6"
BUILDING = "#b8ab96"
DECK = "#15796e"
ROOF = "#653f9a"
GROUND = "#004b78"
OPEN = "#006c52"
CLOSED = "#a2273d"
DYNAMIC = "#675779"
STAIR = "#a34f00"
LADDER = "#982852"

PANEL_W, MAP_H = 1000, 1100
MARGIN, GAP, MAP_TOP = 52, 28, 245
MAP_WIDTH = 2 * PANEL_W + GAP + 2 * MARGIN
HEIGHT = MAP_TOP + MAP_H + 259

GROUND_KINDS = {"exterior", "courtyard", "citadel", "ground"}
UPPER_KINDS = {"deck", "roof"}
DYNAMIC_KINDS = {"breach", "siege_ladder", "siege_tower"}
ZONE_LABELS = {
    "exterior": "ВНЕШНЕЕ ПОЛЕ",
    "courtyard": "ВНЕШНИЙ ГОРОД",
    "citadel": "ЦИТАДЕЛЬ",
    "ground": "УЧАСТОК СУШИ",
}


def load_font(size, bold=False):
    windows_fonts = Path(os.environ.get("WINDIR", "C:/Windows")) / "Fonts"
    segoe = windows_fonts / ("segoeuib.ttf" if bold else "segoeui.ttf")
    dejavus = "DejaVuSans-Bold.ttf" if bold else "DejaVuSans.ttf"
    return ImageFont.truetype(str(segoe) if segoe.is_file() else dejavus, size)


def midpoint(a, b):
    return ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)


def coordinates(point):
    return (point["x"], point["y"])


def is_elevated(edge):
    return edge["start"]["z"] > 0 or edge["end"]["z"] > 0


def dashed(draw, a, b, color, width, dash=9, gap=6):
    length = math.dist(a, b)
    if not length:
        return
    x_step = (b[0] - a[0]) / length
    y_step = (b[1] - a[1]) / length
    for near in range(0, math.ceil(length), dash + gap):
        far = min(length, near + dash)
        draw.line(
            [(a[0] + x_step * near, a[1] + y_step * near), (a[0] + x_step * far, a[1] + y_step * far)],
            fill=color,
            width=width,
        )


def circle(draw, point, radius, fill, outline=None, width=1):
    x, y = point
    draw.ellipse((x - radius, y - radius, x + radius, y + radius), fill, outline, width)


def diamond(draw, point, radius, color):
    x, y = point
    draw.polygon(((x - radius, y), (x, y - radius), (x + radius, y), (x, y + radius)), fill=color)


def closed_gate_mark(draw, center, changes):
    x, y = center
    radius = 8
    if changes:
        circle(draw, center, radius + 4, PAPER, OPEN, 3)
    draw.line((x - radius, y - radius, x + radius, y + radius), fill=CLOSED, width=3)
    draw.line((x - radius, y + radius, x + radius, y - radius), fill=CLOSED, width=3)


def tag(draw, position, caption, font, color, anchor="mm"):
    box = draw.textbbox(position, caption, font=font, anchor=anchor)
    x1, y1, x2, y2 = box
    draw.rounded_rectangle((x1 - 8, y1 - 5, x2 + 8, y2 + 5), radius=6, fill=PAPER)
    draw.text(position, caption, fill=color, font=font, anchor=anchor)


def gate_label(edge):
    # The export uses an English name for each stock portal.
    label = edge.get("label", edge["id"]).lower()
    if "citadel" in label or "inner" in label:
        return "Ворота цитадели"
    if "north" in label:
        return "Северные ворота"
    if "west" in label:
        return "Западные ворота"
    # Fallback for exporters that have stable IDs but omit human-readable labels.
    x, y = midpoint(coordinates(edge["start"]), coordinates(edge["end"]))
    if y > 45:
        return "Северные ворота"
    return "Западные ворота" if x < -25 else "Ворота цитадели"


class MapPanel:
    def __init__(self, x, bounds):
        self.x = x
        x_min, y_min, x_max, y_max = bounds
        self.bounds = bounds
        self.scale = min((PANEL_W - 112) / (x_max - x_min), (MAP_H - 90) / (y_max - y_min))
        self.cx = PANEL_W / 2 - (x_min + x_max) * self.scale / 2
        self.cy = MAP_H / 2 + (y_min + y_max) * self.scale / 2

    def point(self, point):
        return (self.cx + point["x"] * self.scale, self.cy - point["y"] * self.scale)

    def paint_grid(self, draw, font):
        x_min, y_min, x_max, y_max = self.bounds
        for world_x in range(math.ceil(x_min / 20) * 20, math.floor(x_max) + 1, 20):
            x, _ = self.point({"x": world_x, "y": 0})
            draw.line((x, 43, x, MAP_H - 45), fill=GRID, width=1)
            draw.text((x, MAP_H - 24), str(world_x), font=font, fill=MUTED, anchor="mm")
        for world_y in range(math.ceil(y_min / 20) * 20, math.floor(y_max) + 1, 20):
            _, y = self.point({"x": 0, "y": world_y})
            draw.line((47, y, PANEL_W - 46, y), fill=GRID, width=1)
            draw.text((32, y), str(world_y), font=font, fill=MUTED, anchor="rm")
        draw.text((PANEL_W - 42, MAP_H - 24), "X", font=font, fill=MUTED, anchor="mm")
        draw.text((32, 29), "Y", font=font, fill=MUTED, anchor="mm")

    def paint_geometry(self, draw, geometry, elevated):
        areas = geometry["areas"]
        obstacle_colors = {"wall": MASONRY, "tower": MASONRY, "gate": MASONRY, "building": BUILDING,
                           "keep": BUILDING, "road": ROAD}
        upper_colors = {"wall": GHOST, "tower": GHOST, "gate": GHOST, "building": "#d2cab9",
                        "keep": "#d2cab9", "road": "#e6dac1"}
        colors = upper_colors if elevated else obstacle_colors
        for area in sorted(areas, key=lambda a: a["kind"] != "road"):
            x1, y2 = self.point(area["min"])
            x2, y1 = self.point(area["max"])
            draw.rectangle((x1, y1, x2, y2), fill=colors.get(area["kind"], BUILDING))
        if elevated:
            for deck in sorted(geometry["decks"], key=lambda a: a["elevation"]):
                x1, y2 = self.point(deck["min"])
                x2, y1 = self.point(deck["max"])
                shape = draw.ellipse if deck["kind"] == "round_tower" else draw.rectangle
                shape((x1, y1, x2, y2), fill="#a2c6bb", outline=DECK, width=1)

    def paint_edge(self, draw, edge):
        kind = edge["kind"]
        start, end = self.point(edge["start"]), self.point(edge["end"])
        if kind == "deck" and edge.get("via") is not None:
            corner = self.point(edge["via"])
            path = (start, corner, end)
            draw.line(path, fill=PAPER, width=7, joint="curve")
            draw.line(path, fill=DECK, width=3, joint="curve")
            circle(draw, corner, 2, DECK)
            return
        center = midpoint(start, end)
        state = edge["state"]
        alternative = edge["west_open_state"]
        if kind == "gate":
            draw.line((start, end), fill=PAPER, width=12)
            if state == "open":
                draw.line((start, end), fill=OPEN, width=7)
            else:
                dashed(draw, start, end, CLOSED, 6, dash=7, gap=5)
                closed_gate_mark(draw, center, alternative == "open")
            return
        colors = {"deck": DECK, "stair": STAIR, "ladder": LADDER, "ground": GROUND}
        color = colors.get(kind, DYNAMIC)
        draw.line((start, end), fill=PAPER, width=7)
        if state == "hypothetical" or kind in DYNAMIC_KINDS:
            dashed(draw, start, end, color, 3, dash=4, gap=4)
            circle(draw, center, 3, PAPER, color, 1)
        elif kind in {"stair", "ladder"}:
            draw.line((start, end), fill=color, width=4)
            # Lower end is hollow; the export can store either orientation.
            lower, upper = (end, start) if edge["start"]["z"] > edge["end"]["z"] else (start, end)
            circle(draw, lower, 4, PAPER, color, 2)
            diamond(draw, upper, 6, color)
        else:
            draw.line((start, end), fill=color, width=3)
            circle(draw, center, 2, color)

    def paint_deck_leaders(self, draw, nodes, edges):
        upper_nodes = {node["id"]: node for node in nodes if node["kind"] in UPPER_KINDS}
        for edge in edges:
            if edge["state"] != "open":
                continue
            for endpoint, anchor in (("from", "start"), ("to", "end")):
                node = upper_nodes.get(edge[endpoint])
                if node is not None:
                    point = self.point(node["position"])
                    draw.line((point, self.point(edge[anchor])), fill=LEADER, width=1)

    def paint_gate_labels(self, draw, edges, fonts):
        for edge in edges:
            if edge["kind"] != "gate":
                continue
            center = midpoint(self.point(edge["start"]), self.point(edge["end"]))
            label = gate_label(edge)
            positions = {
                "Северные ворота": (6, -33, "mm"),
                "Западные ворота": (-20, -23, "rm"),
                "Ворота цитадели": (-19, -23, "rm"),
            }
            dx, dy, anchor = positions[label]
            color = OPEN if "open" in (edge["state"], edge["west_open_state"]) else CLOSED
            tag(draw, (center[0] + dx, center[1] + dy), label, fonts["label"], color, anchor)

    def paint_orientation(self, draw, fonts):
        x, y = PANEL_W - 64, 69
        draw.line((x, y + 34, x, y), fill=INK, width=2)
        draw.polygon(((x, y - 5), (x - 6, y + 8), (x + 6, y + 8)), fill=INK)
        draw.text((x, y - 19), "С", fill=INK, font=fonts["label"], anchor="mm")
        bar_y = MAP_H - 65
        left = PANEL_W - 52 - 20 * self.scale
        right = PANEL_W - 52
        draw.line((left, bar_y, right, bar_y), fill=INK, width=3)
        for x in (left, (left + right) / 2, right):
            draw.line((x, bar_y - 4, x, bar_y + 4), fill=INK, width=2)
        draw.text(((left + right) / 2, bar_y - 14), "20 м", fill=INK, font=fonts["small"], anchor="mm")

    def render(self, page, data, fonts, elevated):
        panel = Image.new("RGB", (PANEL_W, MAP_H), MAP)
        draw = ImageDraw.Draw(panel)
        self.paint_grid(draw, fonts["small"])
        self.paint_geometry(draw, data["geometry"], elevated)
        nodes = data["nodes"]
        edges = [edge for edge in data["edges"] if is_elevated(edge) == elevated]
        if elevated:
            self.paint_deck_leaders(draw, nodes, edges)
        for edge in sorted(edges, key=lambda e: e["state"] != "hypothetical"):
            self.paint_edge(draw, edge)
        if elevated:
            for node in nodes:
                if node["kind"] in UPPER_KINDS:
                    color = ROOF if node["kind"] == "roof" else DECK
                    circle(draw, self.point(node["position"]), 4 if node["kind"] == "roof" else 3, color, PAPER, 1)
        else:
            has_exterior_marker = False
            for node in nodes:
                if node["kind"] not in GROUND_KINDS:
                    continue
                x, y = self.point(node["position"])
                # Exterior representatives can lie far beyond this local fortress crop.
                if 58 < x < PANEL_W - 58 and 46 < y < MAP_H - 83:
                    pocket = node.get("label", "").endswith(" pocket")
                    circle(draw, (x, y), 3 if pocket else 6, GROUND, PAPER, 1 if pocket else 2)
                    if not pocket:
                        tag(draw, (x, y + 24), ZONE_LABELS[node["kind"]], fonts["label"], GROUND)
                        has_exterior_marker |= node["kind"] == "exterior"
            if not has_exterior_marker and any(node["kind"] == "exterior" for node in nodes):
                tag(draw, (72, 81), ZONE_LABELS["exterior"], fonts["label"], GROUND, "lm")
        if not elevated:
            self.paint_gate_labels(draw, edges, fonts)
        self.paint_orientation(draw, fonts)
        page.paste(panel, (self.x, MAP_TOP))


def map_bounds(data):
    geometry = data["geometry"]
    points = [segment[end] for segment in geometry["segments"] for end in ("from", "to")]
    points.extend(area[corner] for area in geometry["decks"] for corner in ("min", "max"))
    xs, ys = zip(*(coordinates(point) for point in points))
    # Leave space for the west approach, the northern gate label and the compass.
    return (min(xs) - 36, min(ys) - 12, max(xs) + 13, max(ys) + 18)


def elevations(nodes, kind):
    heights = sorted({node["position"]["z"] for node in nodes if node["kind"] == kind})
    if not heights:
        return ""
    ends = heights if len(heights) == 1 else [heights[0], heights[-1]]
    figures = "…".join(f"+{height:.2f}".replace(".", ",") for height in ends)
    return f"  {figures} м"


def paint_legend(draw, fonts, nodes):
    columns = [
        ("ПОДЛОЖКА И УЗЛЫ", [
            (MASONRY, "Стена и основание башни"),
            (ROAD, "Дорога"),
            (BUILDING, "Здание, донжон"),
            (GROUND, "Наземная область"),
        ]),
        ("ЯРУСЫ И ПЕРЕХОДЫ", [
            (DECK, "Настил, связь настилов" + elevations(nodes, "deck")),
            (ROOF, "Крыша башни" + elevations(nodes, "roof")),
            (STAIR, "Лестничный марш"),
            (LADDER, "Стационарная лестница"),
            (DYNAMIC, "Пунктир — возможный пролом или осадный подъём"),
        ]),
    ]
    for offset, (title, items) in zip((0, 1300), columns):
        x, y = MARGIN + offset, MAP_TOP + MAP_H + 24
        draw.text((x, y), title, font=fonts["label"], fill="#b9ceda")
        for color, label in items:
            y += 33
            draw.rounded_rectangle((x, y + 5, x + 23, y + 19), radius=4, fill=color, outline="#edf1ee")
            draw.text((x + 34, y), label, font=fonts["body"], fill=PAPER)
    x, y = MARGIN + 570, MAP_TOP + MAP_H + 24
    draw.text((x, y), "СОСТОЯНИЕ ВОРОТ", font=fonts["label"], fill="#b9ceda")
    for changes, text in (
        (False, "Закрыты в обоих состояниях"),
        (True, "Закрыты изначально, открыты во втором сценарии"),
    ):
        y += 33
        draw.rounded_rectangle((x, y + 1, x + 24, y + 25), radius=3, fill=PAPER)
        closed_gate_mark(draw, (x + 12, y + 13), changes)
        draw.text((x + 34, y), text, font=fonts["body"], fill=PAPER)
    y += 33
    draw.text((x, y), "Ромб на линии подъёма отмечает верхнюю точку.", font=fonts["small"], fill="#b9ceda")
    draw.text(
        (MARGIN, HEIGHT - 25),
        "Источник — экспорт BattleCore. Координаты и высоты в метрах. Тонкие линии привязывают точки входа и выхода к узлам настила.",
        font=fonts["small"], fill="#b9ceda", anchor="ls",
    )


def render(data, output):
    if data["schema_version"] != 1:
        raise ValueError(f"unsupported schema version: {data['schema_version']}")
    fonts = {
        "title": load_font(58, True),
        "subtitle": load_font(29),
        "panel": load_font(33, True),
        "body": load_font(22),
        "label": load_font(19, True),
        "small": load_font(17),
    }
    page = Image.new("RGB", (MAP_WIDTH, HEIGHT), PAGE)
    draw = ImageDraw.Draw(page)
    draw.text((MARGIN, 26), "Восточный Дайкан", font=fonts["title"], fill=PAPER)
    draw.text((MARGIN + 2, 103), "Граф проходов крепости", font=fonts["subtitle"], fill="#b9ceda")
    bounds = map_bounds(data)
    for x, title, caption, elevated in (
        (MARGIN, "Наземные проходы", "Дворы, внешнее поле и ворота", False),
        (MARGIN + PANEL_W + GAP, "Стены и башни", "Настилы, крыши и подъёмы с земли", True),
    ):
        draw.rounded_rectangle((x, 159, x + PANEL_W - 1, MAP_TOP + MAP_H), radius=12, fill=PAPER)
        draw.text((x + 19, 169), title, font=fonts["panel"], fill=INK)
        draw.text((x + 20, 211), caption, font=fonts["body"], fill=MUTED)
        MapPanel(x, bounds).render(page, data, fonts, elevated)
    paint_legend(draw, fonts, data["nodes"])
    page.save(output, format="PNG", optimize=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("graph", type=Path, help="BattleCore topology JSON")
    parser.add_argument("png", type=Path, help="output PNG")
    args = parser.parse_args()
    try:
        data = json.loads(args.graph.read_text(encoding="utf-8-sig"))
        render(data, args.png)
    except (OSError, ValueError, KeyError) as error:
        parser.exit(1, f"{parser.prog}: {error}\n")


if __name__ == "__main__":
    main()
