"""Bake battlefield albedo from the terrain recorded by BattleCore."""

import argparse
from dataclasses import dataclass
from hashlib import blake2b
import json
from pathlib import Path
import re
import subprocess

import numpy as np
from PIL import Image


@dataclass(frozen=True)
class Palette:
    low: tuple[int, int, int]
    high: tuple[int, int, int]
    light_crop: tuple[int, int, int]
    dark_crop: tuple[int, int, int]


MEADOW = Palette((103, 123, 74), (157, 157, 98), (179, 155, 101), (116, 91, 60))
LOWLAND = Palette((94, 116, 79), (147, 155, 109), (175, 155, 106), (112, 98, 68))
WOODLAND = Palette((78, 102, 65), (141, 148, 93), (160, 143, 88), (109, 91, 62))
STEPPE = Palette((117, 120, 73), (166, 154, 96), (187, 164, 108), (135, 106, 66))
DRY = Palette((133, 119, 77), (178, 157, 105), (192, 166, 112), (140, 104, 64))
COAST = Palette((116, 118, 85), (175, 165, 126), (182, 162, 116), (134, 112, 81))
SNOW = Palette((153, 169, 166), (202, 213, 214), (185, 193, 184), (152, 156, 142))
JAPAN = Palette((81, 105, 67), (145, 148, 89), (169, 146, 89), (111, 84, 58))

# map: (palette, number of cultivated parcels, field direction in degrees, RGB offset)
# Forests, rivers, roads and built features come from the scenario geometry in Unreal.
SURVEYS = {
    "River": (LOWLAND, 7, 22, (2, 3, -1)),
    "OpenField": (STEPPE, 7, -14, (5, 0, -3)),
    "StoneWalls": (MEADOW, 12, 6, (0, 2, 3)),
    "StirlingBridge": (LOWLAND, 6, 32, (-3, 2, 5)),
    "Cannae": (DRY, 8, -21, (8, 0, -4)),
    "Peipus": (SNOW, 0, 0, (2, 4, 7)),
    "Hill": (MEADOW, 5, -26, (-3, 5, 1)),
    "Waterloo": (LOWLAND, 13, -18, (5, 0, -6)),
    "Agincourt": (LOWLAND, 10, 7, (0, -4, -1)),
    "Pavia": (LOWLAND, 10, 22, (-3, 4, 0)),
    "Poltava": (STEPPE, 8, 11, (-2, 2, 0)),
    "Nagashino": (JAPAN, 12, -19, (4, 0, -3)),
    "Gaugamela": (DRY, 2, 5, (5, 1, -6)),
    "Zama": (DRY, 3, 17, (4, -2, -3)),
    "Kalka": (STEPPE, 1, 17, (-3, -4, -2)),
    "Dorylaeum": (STEPPE, 4, -30, (5, -4, 3)),
    "Grunwald": (WOODLAND, 7, -23, (6, 1, 1)),
    "Crecy": (MEADOW, 10, 32, (0, 0, 5)),
    "Breitenfeld": (MEADOW, 13, 3, (-2, -1, -3)),
    "Lutzen": (MEADOW, 11, -4, (-1, -5, -2)),
    "Kawanakajima": (JAPAN, 12, 17, (3, 2, -2)),
    "Narva": (SNOW, 2, -14, (-2, 0, 4)),
    "Lesnaya": (WOODLAND, 3, 29, (4, -6, 1)),
    "Austerlitz": (SNOW, 9, -18, (-20, -17, -20)),
    "Thermopylae": (COAST, 0, 3, (0, -1, 4)),
    "Issus": (COAST, 4, 21, (3, -2, -1)),
    "Alesia": (MEADOW, 7, -27, (-5, 3, 2)),
    "Chaeronea": (STEPPE, 6, 22, (4, 2, -4)),
    "Hydaspes": (LOWLAND, 5, -10, (5, 8, -1)),
    "Granicus": (STEPPE, 6, -16, (5, 4, -2)),
    "Fraustadt": (SNOW, 7, 15, (-6, -4, 0)),
    "Kliszow": (LOWLAND, 6, -28, (2, 6, 2)),
    "Bouvines": (LOWLAND, 10, 8, (3, -1, -2)),
    "Hastings": (MEADOW, 4, 24, (-3, 4, 4)),
    "Patay": (MEADOW, 11, -17, (5, 0, -5)),
    "Bosworth": (LOWLAND, 5, 13, (-3, 0, 4)),
    "Castillon": (MEADOW, 12, -29, (4, 0, -3)),
    "Jena": (MEADOW, 10, 19, (-5, -4, -3)),
    "Marengo": (LOWLAND, 14, 2, (6, 4, -3)),
    "Wachau": (MEADOW, 13, -7, (-1, -5, -4)),
    "Nordlingen": (MEADOW, 8, 35, (2, 1, 0)),
    "Rocroi": (WOODLAND, 5, -26, (3, 3, -1)),
    "Mikatagahara": (JAPAN, 4, 26, (9, 0, -1)),
    "Okehazama": (JAPAN, 6, -35, (-4, 3, 0)),
    "Sekigahara": (JAPAN, 9, 7, (-1, 1, 0)),
}

SIZE = (2048, 1024)
WIDTH, HEIGHT = SIZE
X, Y = np.meshgrid(
    np.linspace(-1, 1, WIDTH, dtype=np.float32),
    np.linspace(-1, 1, HEIGHT, dtype=np.float32),
)


def noise(rng, width, height):
    grid = rng.uniform(-1., 1., (height, width)).astype(np.float32)
    return np.asarray(Image.fromarray(grid).resize(SIZE, Image.Resampling.BICUBIC))


def smoothstep(low, high, values):
    t = np.clip((values - low) / (high - low), 0., 1.)
    return t * t * (3. - 2. * t)


def field_centers(rng, count, sheltered):
    centers = []
    for _ in range(180):
        if len(centers) >= count:
            break
        point = rng.uniform(-.99, .99, 2)
        px = int((point[0] + 1) * .5 * (WIDTH - 1))
        py = int((point[1] + 1) * .5 * (HEIGHT - 1))
        if sheltered[py, px] < .28 and all(np.linalg.norm(point - other) > .27 for other in centers):
            centers.append(point)
    return centers


def region_mask(regions, warp_x, warp_y, feather):
    result = np.zeros_like(X)
    for x1, y1, x2, y2 in regions:
        cx, cy = (x1 + x2) * .5, (y1 + y2) * .5
        rx, ry = (x2 - x1) * .5, (y2 - y1) * .5
        corner = min(rx, ry, .16) * .55
        dx = np.abs(X - cx + warp_x) - rx + corner
        dy = np.abs(Y - cy + warp_y) - ry + corner
        distance = np.hypot(np.maximum(dx, 0), np.maximum(dy, 0)) + np.minimum(np.maximum(dx, dy), 0) - corner
        result = np.maximum(result, 1. - smoothstep(-feather * .4, feather, distance))
    return result


def woodland_mask(regions, warp_x, warp_y, grain):
    result = np.zeros_like(X)
    for x1, y1, x2, y2 in regions:
        cx, cy = (x1 + x2) * .5, (y1 + y2) * .5
        rx, ry = (x2 - x1) * .5, (y2 - y1) * .5
        dx = (X - cx + warp_x) / max(rx, .025)
        dy = (Y - cy + warp_y) / max(ry, .025)
        distance = np.hypot(dx, dy)
        # Rounded, feathered stands with canopy gaps conceal the original tactical boxes.
        edge = 1.05 + .11 * np.sin(4.7 * dx + 2.9 * dy) + .13 * grain
        mask = 1. - smoothstep(.62, 1.18, distance / edge)
        result = np.maximum(result, mask)
    return result


def lerp(color, painted, opacity):
    mask = opacity[..., None]
    return color * (1. - mask) + painted * mask


def farm_mosaic(color, palette, count, heading, bend, grain, sheltered, rng):
    # Neighbouring plots share a local orientation and thin boundaries. Larger pastoral
    # clearings break up the whole grid before it approaches woods, roads or wet ground.
    yaw = np.deg2rad(heading)
    u = (X * np.cos(yaw) + Y * np.sin(yaw)) * 3.8 + .20 * bend
    v = (Y * np.cos(yaw) - X * np.sin(yaw)) * 4.4 + .21 * np.sin(u * 1.26) + .22 * bend
    cell_x, cell_y = np.floor(u), np.floor(v)
    local_x, local_y = u - cell_x, v - cell_y
    seed = np.sin(cell_x * 12.9898 + cell_y * 78.233 + rng.uniform(0., 49.)) * 43758.547
    seed -= np.floor(seed)
    seam = np.minimum(np.minimum(local_x, 1 - local_x), np.minimum(local_y, 1 - local_y))
    parcel = smoothstep(.015, .11, seam)
    bank = smoothstep(.18, .91, seed)
    low = np.array(palette.dark_crop, dtype=np.float32)
    high = np.array(palette.light_crop, dtype=np.float32)
    crops = lerp(low, high, bank)
    phase = np.where(seed > .53, v, u) * 163. + 1.07 * np.sin(u * 2.4)
    crops += (3.9 * np.sin(phase) + 3.2 * grain)[..., None]
    patch = smoothstep(.94 - .051 * count, .86, seed) * parcel * (1. - sheltered) * .67
    return lerp(color, crops, patch)


def lay_fields(color, rng, palette, count, heading, bend, grain, zones, sheltered, has_painting, row_contrast):
    if count >= 7 and not has_painting:
        color = farm_mosaic(color, palette, count, heading, bend, grain, sheltered, rng)
        count = (count + 1) // 2
    parcels = [
        (cx, cy, *rng.uniform((.09, .045), (.24, .14)), heading + rng.uniform(-20., 20.), .69)
        for cx, cy in field_centers(rng, count, sheltered)
    ] if not has_painting else []
    for x1, y1, x2, y2 in zones.get("cultivated", []):
        # The in-game footprint marks the farmed area. A large field can contain several parcels.
        width, height = x2 - x1, y2 - y1
        division = 2 if max(width, height) > .52 else 1
        for part in range(division):
            if width >= height:
                cx, cy = x1 + (part + .5) * width / division, (y1 + y2) * .5
                rx, ry, yaw = width * .46 / division, height * .45, rng.uniform(-9., 9.)
            else:
                cx, cy = (x1 + x2) * .5, y1 + (part + .5) * height / division
                rx, ry, yaw = height * .46 / division, width * .45, 90. + rng.uniform(-9., 9.)
            parcels.append((cx, cy, rx, ry, yaw, .38 if has_painting else .87))

    light = np.array(palette.light_crop, dtype=np.float32)
    dark = np.array(palette.dark_crop, dtype=np.float32)
    for cx, cy, rx, ry, direction, opacity in parcels:
        yaw = np.deg2rad(direction)
        along = (X - cx) * np.cos(yaw) + (Y - cy) * np.sin(yaw)
        across = (Y - cy) * np.cos(yaw) - (X - cx) * np.sin(yaw)
        across += ry * (.19 * bend + .13 * np.sin(14. * along + cx))
        along += rx * .14 * bend
        u, v = np.abs(along / rx), np.abs(across / ry)
        shape = np.maximum(np.maximum(u, v), (u + v) * .56) - .027 * grain
        border = 1. - smoothstep(.93, 1.06, shape)
        mask = border * opacity * (1. - sheltered)
        tone = rng.uniform(.08, .92)
        crop = (1. - tone) * light + tone * dark
        furrows = np.sin(across * rng.uniform(420., 840.) + 1.25 * np.sin(along * 17.) + .6 * grain)
        harvest = np.sin(across * 107.0 + along * 64.0) * 1.2
        raised_edge = smoothstep(.88, .99, shape) * border
        painted = crop + (row_contrast * furrows + 5.5 * grain + 4.2 * bend +
                          row_contrast / 5.6 * harvest - 4.4 * raised_edge)[..., None]
        color = lerp(color, painted, mask)
    return color


def bake(name, recipe, layout, art=None):
    palette, count, heading, offset = recipe
    seed = int.from_bytes(blake2b(name.encode("ascii"), digest_size=8).digest(), "little")
    rng = np.random.default_rng(seed)
    broad = noise(rng, 7, 5)
    medium = noise(rng, 24, 16)
    grain = noise(rng, 118, 79)
    powder = noise(rng, 480, 280)
    zones = layout["zones"]
    elevation = np.array(layout["elevation_m"], dtype=np.float32)
    width, height = layout["field_m"]
    dy, dx = np.gradient(elevation, height / (elevation.shape[0] - 1), width / (elevation.shape[1] - 1))
    slope = np.asarray(Image.fromarray(np.hypot(dx, dy)).resize(SIZE, Image.Resampling.BILINEAR))
    contour = np.asarray(Image.fromarray(elevation).resize(SIZE, Image.Resampling.BICUBIC))
    contour = contour / max(float(np.max(np.abs(elevation))), 1.)
    rock = smoothstep(.08, .41, slope + .047 * medium + .024 * grain)
    land = smoothstep(-.92, .94, .63 * broad + .30 * medium + .24 * grain + .30 * contour)
    color = lerp(np.array(palette.low, dtype=np.float32), np.array(palette.high, dtype=np.float32), land)
    if art is not None:
        with Image.open(art) as image:
            color = lerp(color, np.asarray(image.convert("RGB").resize(SIZE, Image.Resampling.LANCZOS)), .60 * np.ones_like(X))

    warp_x = .022 * medium + .013 * grain
    warp_y = .025 * broad + .010 * powder
    forest = woodland_mask(zones.get("forest", []), warp_x, warp_y, grain)
    marsh = region_mask(zones.get("marsh", []), warp_x, warp_y, .046)
    # Crossings and their connecting road use fixed world metres even if the atlas is stretched.
    # Let their geometry carry the visible banks and verge on maps with a crossing strip.
    water_areas = [] if layout["fixed_crossings"] else zones.get("water", [])
    road_areas = [] if layout["fixed_crossings"] else zones.get("road", [])
    water = region_mask(water_areas, warp_x * .27, warp_y * .27, .037)
    road = region_mask(road_areas, warp_x * .19, warp_y * .19, .016)
    sheltered = np.maximum.reduce([forest, marsh, water, road, rock])
    # Agincourt's cropped ground reads through parcel color and wet soil, without repeated rows.
    row_contrast = {"Agincourt": 0.0, "Alesia": 0.0, "Wachau": 1.8}.get(name, 5.6)
    color = lay_fields(color, rng, palette, count, heading, medium, grain, zones, sheltered, art is not None,
                       row_contrast)

    # The soft ground tone under the trees follows the playable groves and their irregular edges.
    wood = np.array(palette.low, dtype=np.float32) * .81 + np.array((0., 3., 3.), dtype=np.float32)
    if palette == SNOW:
        wood = np.array((119., 141., 141.), dtype=np.float32)
    litter = wood + (7. * grain + 5. * medium + 3.8 * powder)[..., None]
    color = lerp(color, litter, forest * .50)
    bog = np.array((91., 114., 82.), dtype=np.float32) + (12. * medium + 6. * grain)[..., None]
    color = lerp(color, bog, np.maximum(marsh * .63, water * .45))

    stone = np.array((148., 140., 114.) if palette != SNOW else (153., 164., 163.), dtype=np.float32)
    scatter = stone + (8.5 * medium + 8.0 * grain + 5.7 * powder)[..., None]
    color = lerp(color, scatter, rock * (.76 if name == "Thermopylae" else .37))
    color += np.array(offset, dtype=np.float32) + (3.8 * grain + 2.3 * powder)[..., None]
    return Image.fromarray(np.clip(np.rint(color), 0, 255).astype(np.uint8))


def main():
    project = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--battle-cli", type=Path, required=True)
    parser.add_argument("--out", type=Path, default=project / "SourceAssets/Terrain/SurveyMaps")
    parser.add_argument("--only", choices=sorted(SURVEYS), nargs="+")
    args = parser.parse_args()
    source = project / "Plugins/RegimentBattle/Source/RegimentBattleRuntime/Private/RegimentMissionPreset.cpp"
    table = source.read_text(encoding="utf-8").split("PresetTerrains[] =")[1].split("};")[0]
    keys = set(re.findall(r'MarchTerrain::\w+,\s*TEXT\("([^"]+)"\)', table))
    core = (project.parent.parent / "BattleCore/include/battle/MarchMission.h").read_text(encoding="utf-8")
    order = [value.strip() for value in core.split("enum class MarchTerrain {")[1].split("}")[0].split(",")]
    expected = SURVEYS.keys() | {"Borodino"}
    if keys != expected or set(order) != expected:
        raise ValueError(f"Terrain palette coverage differs from the mission catalogue: {keys ^ expected}")

    fields = {}
    for path in sorted((project / "Content/Battle/HistoricalPresets").glob("*.json")):
        preset = json.loads(path.read_text(encoding="utf-8-sig"))
        if preset.get("field"):
            fields.setdefault(preset["terrain"], preset["field"])

    args.out.mkdir(parents=True, exist_ok=True)
    maps = args.only or SURVEYS
    for name in maps:
        field = fields.get(name, {"width_m": 680, "height_m": 450})
        result = subprocess.run([
            str(args.battle_cli.resolve()), "survey-layout", "--terrain", str(order.index(name)),
            "--width", str(field["width_m"]), "--height", str(field["height_m"]),
        ], check=True, capture_output=True, text=True)
        art = project / "SourceAssets/Terrain/T_Survey_Sekigahara_Original.png" if name == "Sekigahara" else None
        bake(name, SURVEYS[name], json.loads(result.stdout), art).save(
            args.out / f"T_Survey_{name}_Albedo.png", compress_level=5)
        print(f"{name}: {field['width_m']} x {field['height_m']} m", flush=True)
    print(f"Baked {len(maps)} battlefield maps at {WIDTH} x {HEIGHT}")


if __name__ == "__main__":
    main()
