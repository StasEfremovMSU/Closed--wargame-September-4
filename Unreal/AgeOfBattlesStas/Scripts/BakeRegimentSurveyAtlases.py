"""Bake battlefield albedo from the terrain recorded by BattleCore."""

import argparse
from dataclasses import dataclass
from hashlib import blake2b
import json
from pathlib import Path
import re
import subprocess

import numpy as np
from PIL import Image, ImageDraw, ImageFilter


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
    "Cannae": (DRY, 0, 0, (1, 4, -6)),
    "Peipus": (SNOW, 0, 0, (2, 4, 7)),
    "Hill": (MEADOW, 5, -26, (-3, 5, 1)),
    "Waterloo": (LOWLAND, 13, -18, (5, 0, -6)),
    "Agincourt": (LOWLAND, 10, 7, (0, -4, -1)),
    "Pavia": (LOWLAND, 10, 22, (-3, 4, 0)),
    "Poltava": (STEPPE, 8, 11, (-2, 2, 0)),
    "Nagashino": (JAPAN, 12, -19, (4, 0, -3)),
    "Gaugamela": (DRY, 0, 0, (9, 0, -4)),
    "Zama": (DRY, 3, 17, (4, -2, -3)),
    "Kalka": (MEADOW, 0, 0, (-6, -1, -3)),
    "Dorylaeum": (DRY, 0, 0, (6, -1, 0)),
    "Grunwald": (WOODLAND, 7, -23, (6, 1, 1)),
    "Crecy": (MEADOW, 10, 32, (0, 0, 5)),
    "Breitenfeld": (MEADOW, 13, 3, (-2, -1, -3)),
    "Lutzen": (MEADOW, 11, -4, (-1, -5, -2)),
    "Kawanakajima": (JAPAN, 12, 17, (3, 2, -2)),
    "Narva": (SNOW, 2, -14, (-2, 0, 4)),
    "Lesnaya": (WOODLAND, 0, 0, (4, -6, 1)),
    "Austerlitz": (SNOW, 0, 0, (-20, -17, -20)),
    "Borodino": (MEADOW, 0, 0, (0, 0, 0)),
    "Thermopylae": (COAST, 0, 3, (0, -1, 4)),
    "Issus": (COAST, 4, 21, (3, -2, -1)),
    "Alesia": (MEADOW, 7, -27, (-5, 3, 2)),
    "Chaeronea": (STEPPE, 6, 22, (4, 2, -4)),
    "Hydaspes": (LOWLAND, 0, 0, (-4, 8, -5)),
    "Granicus": (STEPPE, 0, 0, (3, 5, -3)),
    "Fraustadt": (SNOW, 0, 0, (-6, -4, 0)),
    "Kliszow": (LOWLAND, 6, -28, (2, 6, 2)),
    "Bouvines": (LOWLAND, 10, 8, (3, -1, -2)),
    "Hastings": (MEADOW, 0, 0, (-3, 4, 4)),
    "Patay": (MEADOW, 11, -17, (5, 0, -5)),
    "Bosworth": (LOWLAND, 5, 13, (-3, 0, 4)),
    "Castillon": (MEADOW, 12, -29, (4, 0, -3)),
    "Jena": (MEADOW, 10, 19, (-5, -4, -3)),
    "Marengo": (LOWLAND, 14, 2, (6, 4, -3)),
    "Wachau": (MEADOW, 13, -7, (-1, -5, -4)),
    "Nordlingen": (MEADOW, 8, 35, (2, 1, 0)),
    "Rocroi": (WOODLAND, 0, 0, (3, 3, -1)),
    "Mikatagahara": (JAPAN, 4, 26, (9, 0, -1)),
    "Okehazama": (JAPAN, 6, -35, (-4, 3, 0)),
    "Sekigahara": (JAPAN, 9, 7, (-1, 1, 0)),
}

ATLAS_SIZE = (4096, 2048)


class SurveyGrid:
    def __init__(self, size):
        self.size = size
        width, height = size
        self.x, self.y = np.meshgrid(np.linspace(-1, 1, width, dtype=np.float32),
                                    np.linspace(-1, 1, height, dtype=np.float32))

    def noise(self, rng, width, height):
        samples = rng.uniform(-1., 1., (height, width)).astype(np.float32)
        return np.asarray(Image.fromarray(samples).resize(self.size, Image.Resampling.BICUBIC))


def smoothstep(low, high, values):
    t = np.clip((values - low) / (high - low), 0., 1.)
    return t * t * (3. - 2. * t)


def field_centers(rng, count, sheltered):
    height, width = sheltered.shape
    centers = []
    for _ in range(180):
        if len(centers) >= count:
            break
        point = rng.uniform(-.99, .99, 2)
        px = int((point[0] + 1) * .5 * (width - 1))
        py = int((point[1] + 1) * .5 * (height - 1))
        if sheltered[py, px] < .28 and all(np.linalg.norm(point - other) > .27 for other in centers):
            centers.append(point)
    return centers


def region_mask(grid, regions, warp_x, warp_y, feather):
    X, Y = grid.x, grid.y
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


def woodland_mask(grid, regions, warp_x, warp_y, grain):
    X, Y = grid.x, grid.y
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


def farm_mosaic(grid, color, palette, count, heading, bend, grain, sheltered, rng):
    # One shared boundary per pair of adjoining plots, with a narrow grassy verge.
    # Jittered sites break up the parcel sizes without bending furrows into bands.
    yaw = np.deg2rad(heading)
    X, Y = grid.x, grid.y
    u = (X * np.cos(yaw) + Y * np.sin(yaw)) * 4.7 + .075 * bend
    v = (Y * np.cos(yaw) - X * np.sin(yaw)) * 5.2 + .090 * bend
    cell_x, cell_y = np.floor(u), np.floor(v)
    first = np.full_like(X, np.inf)
    second = first.copy()
    owner = np.zeros_like(X)
    phase = np.zeros_like(X)
    salt = rng.uniform(0., 49.)
    for offset_x in (-1, 0, 1):
        for offset_y in (-1, 0, 1):
            x, y = cell_x + offset_x, cell_y + offset_y
            cell = x * 12.9898 + y * 78.233 + salt
            seed = np.sin(cell) * 43758.547
            seed -= np.floor(seed)
            jitter = np.cos(cell * 1.49) * 13978.618
            jitter -= np.floor(jitter)
            distance = (u - x - .24 - .52 * seed) ** 2 + (v - y - .24 - .52 * jitter) ** 2
            closer = distance < first
            second = np.where(closer, first, np.minimum(second, distance))
            first = np.minimum(first, distance)
            owner = np.where(closer, seed, owner)
            # Direction is constant within each parcel, so rows never ripple across the whole terrain.
            direction = (jitter - .5) * 1.1 + (seed > .56) * (np.pi * .5)
            local_phase = (np.cos(direction) * (u - x) + np.sin(direction) * (v - y)) * 106.0
            phase = np.where(closer, local_phase, phase)

    distance_to_verge = second - first + .013 * grain
    parcel = smoothstep(.015, .065, distance_to_verge)
    tone = smoothstep(.20, .95, owner)
    low = np.array(palette.dark_crop, dtype=np.float32) * .90
    high = np.array(palette.light_crop, dtype=np.float32) * 1.04
    crops = lerp(low, high, tone)
    crops += (1.7 * np.sin(phase) + 4.5 * grain + 2.4 * bend)[..., None]
    patch = smoothstep(.78 - .055 * count, .86 - .028 * count, owner) * (1. - sheltered)
    with_verge = lerp(color, color * .79, (1. - parcel) * patch * .55)
    return lerp(with_verge, crops, parcel * patch * .84)


def lay_fields(grid, color, rng, palette, count, heading, bend, grain, zones, sheltered,
               has_painting, row_contrast):
    if count >= 7 and not has_painting:
        color = farm_mosaic(grid, color, palette, count, heading, bend, grain, sheltered, rng)
        count = 0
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
    X, Y = grid.x, grid.y
    for cx, cy, rx, ry, direction, opacity in parcels:
        yaw = np.deg2rad(direction)
        along = (X - cx) * np.cos(yaw) + (Y - cy) * np.sin(yaw)
        across = (Y - cy) * np.cos(yaw) - (X - cx) * np.sin(yaw)
        if has_painting:
            across += ry * (.19 * bend + .13 * np.sin(14. * along + cx))
            along += rx * .14 * bend
        else:
            across += ry * .065 * bend
            along += rx * .072 * bend
        u, v = np.abs(along / rx), np.abs(across / ry)
        shape = np.maximum(np.maximum(u, v), (u + v) * .56) - .027 * grain
        border = 1. - smoothstep(.93, 1.06, shape)
        mask = border * opacity * (1. - sheltered)
        if not has_painting and count == 0:
            # Keep the exported cultivated region legible while allowing its smaller plots to show through.
            mask *= .44
        tone = rng.uniform(.08, .92)
        crop = (1. - tone) * light + tone * dark
        furrows = np.sin(across * rng.uniform(420., 840.) + 1.25 * np.sin(along * 17.) + .6 * grain)
        harvest = np.sin(across * 107.0 + along * 64.0) * 1.2
        raised_edge = smoothstep(.88, .99, shape) * border
        rows = row_contrast * furrows + row_contrast / 5.6 * harvest
        painted = crop + (rows + 5.5 * grain + 4.2 * bend - 4.4 * raised_edge)[..., None]
        color = lerp(color, painted, mask)
    return color


def river_soil(grid, color, layout, medium, grain, powder):
    # Keep wet grass continuous past the joints of the floodplain reaches.
    zones = layout["zones"]
    if not layout["fixed_crossings"]:
        reaches = sorted(zones["water"])
        shore = np.interp(grid.x[0], [(a+c)*.5 for a, _, c, _ in reaches],
                          [b for _, b, _, _ in reaches]).astype(np.float32)
        distance = shore - grid.y + .065 * medium + .032 * grain
        wet = 1. - smoothstep(.02, .38, distance)
        silt = smoothstep(.05, .72, .6 * medium + .42 * grain + .22 * powder)
        color = lerp(color, np.array((66, 101, 69), np.float32), wet * .74)
        return lerp(color, np.array((136, 146, 98), np.float32), wet * silt * .79)

    # In metres. Derive each approach from the exported roads, following the
    # centreline in PrepareRegimentMappedGround only within the gravel fan.
    width, height = layout["field_m"]
    x, y = grid.x * (.5 * width), grid.y * (.5 * height)
    bank = zones["water"][0][2] * width * .5
    distance = np.abs(x) - bank
    wet = 1. - smoothstep(0., 26., distance + 7. * medium + 4. * grain)
    color = lerp(color, np.array((82, 105, 61), np.float32), wet * .72)
    weight = smoothstep(0., 26., distance - 1.8)
    fan = np.zeros_like(x)
    for center in sorted({(b+d)*.25*height for _, b, _, d in zones["road"]}):
        bend = weight * (5.4 * np.sin(.029*x + .041*center) +
                         1.8 * np.sin(.067*x - .101*center) + .16*center)
        edge = np.abs(y - center - bend) + 1.3 * grain + .65 * powder
        fan = np.maximum(fan, 1. - smoothstep(2., 9. - 4. * weight, edge))
    gravel = np.array((184, 159, 108), np.float32) + (9. * powder + 8. * grain)[..., None]
    return lerp(color, gravel, fan * .82 * (1. - smoothstep(12., 47., distance)))


def dry_plain(grid, color, harvest, medium, grain, powder):
    # Broken patches of chalk and exposed earth. Keep the centre open.
    drift = .58 * medium + .38 * grain + .18 * powder
    chalk = np.array((201, 175, 123), np.float32) + (9. * grain + 5. * powder)[..., None]
    color = lerp(color, chalk, .42 * smoothstep(.15, .78, drift))
    if not harvest:
        edge = np.abs(grid.y) + .18 * drift + .04 * grid.x
        return lerp(color, chalk, .51 * (1. - smoothstep(.14, .56, edge)))

    # Same field margins as RegimentAncientKit. Leave breaks in the stubble
    # and keep the furrows faint enough to read the formations above them.
    margin = np.abs(grid.y - .28 * grid.x) - .72 + .007 * grain + .003 * powder
    outer = smoothstep(.58, .63, np.abs(grid.y))
    rows = np.sin(615. * margin + 6. * medium)
    stubble = np.array((181, 149, 83), np.float32) + (12. * drift + 2. * rows)[..., None]
    color = lerp(color, stubble, outer * smoothstep(-.012, .023, margin) * .63)
    verge = (1. - smoothstep(.003, .021, np.abs(margin))) * smoothstep(-.68, .01, drift)
    return lerp(color, np.array((105, 98, 53), np.float32), outer * verge * .53)


def ford_valley(grid, color, layout, dry, medium, grain, powder):
    # The last reaches of the exported stream are the shallow stretches.
    width, _ = layout["field_m"]
    zones = layout["zones"]
    bank = zones["water"][0][2]
    distance = (np.abs(grid.x) - bank) * (.5 * width)
    texture = .57 * medium + .39 * grain + .22 * powder
    if dry:
        # Loose pale stone on the slopes around the four outcrops.
        scree = np.zeros_like(grid.x)
        for cx, cy in ((-.70, .72), (-.34, .84), (.72, -.78), (.52, -.62)):
            radius = np.hypot((grid.x - cx) * 5., (grid.y - cy) * 7.)
            scree = np.maximum(scree, 1. - smoothstep(.18, 1.36, radius + .56 * texture))
        chips = np.array((206, 181, 139), np.float32) + (22. * grain + 26. * powder)[..., None]
        color = lerp(color, chips, .70 * scree + .21 * smoothstep(.13, .72, texture))
    else:
        # Extend the two marshes well beyond their tactical boxes with ragged sedge beds.
        sedge = woodland_mask(grid, zones["marsh"], .08 * medium, .046 * grain, grain)
        damp = smoothstep(.53, .98, np.abs(grid.y) + .29 * texture)
        color = lerp(color, np.array((71, 95, 62), np.float32), .49 * damp + .43 * sedge)

    wet = 1. - smoothstep(0., 34. if dry else 59., distance + 28. * texture)
    fringe = 1. - smoothstep(0., 14., distance + 8. * grain + 3. * powder)
    color = lerp(color, np.array((88, 106, 61), np.float32), .66 * wet)
    color = lerp(color, np.array((72, 72, 50), np.float32), .77 * fringe)
    fan = np.zeros_like(distance)
    for center in sorted({(b+d)*.5 for _, b, _, d in zones["road"]}):
        low, high = next((b, d) for _, b, _, d in zones["water"] if b < center < d)
        across = (grid.y - center) / ((high - low) * .5)
        radius = np.hypot(across, np.maximum(distance, 0.) / 22.)
        fan = np.maximum(fan, 1. - smoothstep(.34, 1.17, radius + .35 * texture))
    gravel = np.array((189, 164, 119), np.float32) + (13. * grain + 18. * powder)[..., None]
    return lerp(color, gravel, .86 * fan)


def ice_fissures(grid, rng):
    # Short angular offshoots originate on the parent seam. Draw at atlas
    # resolution so cost depends on total length instead of one mask per segment.
    lines = Image.new("L", grid.size)
    pen = ImageDraw.Draw(lines)
    scale = grid.size[0] / 4096.
    for _ in range(24):
        point = rng.uniform((0., .51), (1., 1.)) * grid.size
        angle = rng.uniform(0., np.pi * 2.)
        for _ in range(rng.integers(6, 18)):
            angle += rng.normal(0., .29)
            end = point + scale * rng.uniform(14., 54.) * np.array((np.cos(angle), np.sin(angle)))
            pen.line([tuple(point), tuple(end)], 245, max(1, round(2 * scale)))
            if rng.random() < .25:
                branch = angle + rng.choice((-1., 1.)) * rng.uniform(.53, 1.25)
                tip = point
                for ink in (182, 149, 98, 54):
                    branch += rng.normal(0., .28)
                    fork = tip + scale * rng.uniform(9., 32.) * np.array((np.cos(branch), np.sin(branch)))
                    pen.line([tuple(tip), tuple(fork)], ink)
                    tip = fork
            point = end
    return np.asarray(lines.filter(ImageFilter.GaussianBlur(.72 * scale)), np.float32) / 255.


def frozen_lake(grid, color, width, rng, broad, medium, grain):
    # Shore and transition match M_RegimentMappedGround.
    map_x = 50. * width * grid.x
    shore = .020 + .027 * np.sin(map_x * .00013) + .008 * np.sin(map_x * .00041)
    distance = grid.y * .5 - shore
    ice = smoothstep(-.018, .039, distance)
    # Broad patches of exposed ice interrupt the wind trails. Keep the two
    # directional layers faint so they only fray the edges of the drifts.
    sweep = .15 * grid.noise(rng, 12, 49) + .06 * grid.noise(rng, 47, 189)
    wind = .29 * broad + .51 * medium + .24 * grain + sweep
    snow = smoothstep(-.09, .78, wind)
    snow = np.maximum(snow, .55 * smoothstep(.83, 1.04, grid.y + .09 * wind))
    rim = 1. - smoothstep(.002, .046, np.abs(distance + .016 * wind))
    blue = np.array((119, 158, 177), np.float32) + (15. * wind + 6. * grain)[..., None]
    color = lerp(color, blue, .72 * ice)
    color -= (ice_fissures(grid, rng) * ice * 62.)[..., None]
    return lerp(color, np.array((226, 234, 237), np.float32), np.maximum(.73 * snow, rim * .69))


def ground_brush(path, seed, size):
    # Reuse the texture of the original painting without transferring its fields or palette.
    with Image.open(path) as source:
        painted = source.convert("L").resize(size, Image.Resampling.LANCZOS)
    if seed & 1:
        painted = painted.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
    if seed & 2:
        painted = painted.transpose(Image.Transpose.FLIP_TOP_BOTTOM)
    mid = painted.filter(ImageFilter.GaussianBlur(radius=48.))
    return np.clip(np.asarray(painted, dtype=np.float32) - np.asarray(mid, dtype=np.float32), -38., 38.)


LATE_MEDIEVAL = {"Crecy", "Grunwald", "Agincourt", "Patay", "Castillon", "Bosworth"}


def medieval_ground(name, grid, zones, contour, broad, medium, grain, powder, forest, rng):
    """Paint the relief and land use directly, leaving track surfaces to the road meshes."""
    x, y = grid.x, grid.y
    broken = .52 * medium + .38 * grain + .22 * powder
    wash = .52 * broad + broken
    dx = .045 * medium + .019 * grain + .009 * powder
    dy = .054 * broad + .032 * grain + .011 * powder

    def stain(base, pigment, weight):
        return lerp(base, np.asarray(pigment, np.float32), weight)

    def meadow(low, high):
        return stain(np.asarray(low, np.float32), high, smoothstep(-.89, .93, wash + .26 * contour))

    fields = woodland_mask(grid, zones["cultivated"], dx, dy, grain)
    if name == "Crecy":
        color = meadow((72, 104, 51), (174, 159, 81))
        color = stain(color, (164, 119, 68), fields * .74)
        # Exposed chalk along the oblique ridge, broken by islands of turf.
        chalk = smoothstep(.16, .86, contour + .36 * broken)
        color = stain(color, (215, 195, 146), chalk * (.74 + .26 * smoothstep(-.6, .2, wash)))
    elif name == "Grunwald":
        color = meadow((68, 109, 50), (155, 159, 73))
        sun = smoothstep(-.34, .68, contour - .44 * np.abs(y) + .64 * wash)
        color = stain(color, (202, 167, 66), sun * (.71 + .29 * smoothstep(-.65, .5, broken)))
        color = stain(color, (153, 114, 54), fields * .48)
    elif name == "Agincourt":
        color = meadow((56, 83, 47), (144, 142, 71))
        passage = np.abs(y + dy) + .23 * np.abs(x) - .11 * wash
        mud = np.maximum(fields, 1. - smoothstep(.32, .67, passage))
        # Streaks of turned earth and cool, wet hollows between the two woods.
        clods = grid.noise(rng, 260, 453)
        soil = stain(np.array((66, 54, 43), np.float32), (154, 107, 65),
                     smoothstep(-.81, .94, wash + .42 * clods))
        color = lerp(color, soil, mud)
    elif name == "Patay":
        color = meadow((121, 127, 56), (206, 166, 82))
        color = stain(color, (152, 100, 54), fields * .81)
        swale = smoothstep(.08, .74, -contour + .29 * broken)
        color = stain(color, (219, 188, 126), swale)
        # Thorn margins at the cross-track, on either side of the opening.
        hedge = woodland_mask(grid, [(-.12, -.4, .08, -.08), (-.06, .08, .13, .23),
                                    (-.19, .32, -.10, .59)], dx * .5, dy * .5, grain)
        color = stain(color, (73, 99, 46), hedge * .89)
    elif name == "Castillon":
        color = meadow((62, 107, 60), (156, 156, 79))
        color = stain(color, (161, 122, 70), fields * .76)
        camp = np.hypot((x + .30 + dx) / .36, (y + dy) / .54)
        color = stain(color, (185, 136, 83), 1. - smoothstep(.53, 1.14, camp + .23 * broken))
        floodplain = smoothstep(.03, .60, -contour + .28 * broken)
        ditches = region_mask(grid, zones["marsh"], dx * .32, dy * .35, .038)
        color = stain(color, (47, 81, 64), np.maximum(floodplain, ditches))
    else:  # Redemore lies below the dry eastern rise at Bosworth.
        color = meadow((67, 107, 55), (153, 155, 75))
        color = stain(color, (152, 110, 63), fields * .68)
        color = stain(color, (194, 166, 93), smoothstep(.10, .94, contour + .34 * broken))
        rushes = smoothstep(.01, .23, -contour + .11 * broken)
        color = stain(color, (70, 89, 46), rushes)
        marsh = region_mask(grid, zones["marsh"], dx, dy, .072)
        peat = stain(np.array((32, 58, 55), np.float32), (87, 74, 44),
                     smoothstep(-.47, .77, broken))
        color = lerp(color, peat, np.maximum(marsh, smoothstep(.13, .30, -contour + .09 * broken)))

    if "road" in zones:
        verge = region_mask(grid, zones["road"], dx * .35, dy * .35, .064)
        color = stain(color, (204, 165, 104), verge * (.30 + .18 * smoothstep(-.4, .7, broken)))
    color = stain(color, (43, 69, 37), forest * .81)
    flecks = grid.noise(rng, 932, 634)
    grit = grid.noise(rng, 2200, 1300)
    color += (13. * broken + 7. * powder + (10. + 4. * grain) * flecks + 7. * grit)[..., None]
    return color


EARLY_MODERN_GROUND = {"Breitenfeld", "Nordlingen", "Okehazama", "Nagashino"}


def early_modern_ground(name, grid, layout, contour, broad, medium, grain, powder, rng):
    """Paint the land around the surveyed features, which are drawn separately in Unreal."""
    x, y = grid.x, grid.y
    zones = layout["zones"]
    mottling = .58 * medium + .39 * grain + .22 * powder
    wash = .59 * broad + .63 * medium + .16 * grain
    warp_x = .075 * medium + .025 * grain
    warp_y = .065 * broad + .035 * grain
    forest = woodland_mask(grid, zones.get("forest", []), warp_x, warp_y, grain)

    def stain(base, pigment, weight):
        return lerp(base, np.asarray(pigment, np.float32), weight)

    def ground(low, high):
        return stain(np.asarray(low, np.float32), high, smoothstep(-.83, .91, wash))

    if name == "Breitenfeld":
        color = ground((78, 111, 58), (140, 150, 84))
        # Wide, interrupted harvest areas feather into meadow at the northern and southern margins.
        open_land = np.abs(y + .12 * x + .21 * broad) + .23 * medium + .036 * grain
        harvested = (1. - smoothstep(.40, .93, open_land)) * smoothstep(-.83, .06, wash)
        fields = woodland_mask(grid, zones["cultivated"], .095 * medium, .085 * broad, grain)
        harvested = np.maximum(harvested, .86 * fields)
        sections = smoothstep(-.48, .57, .48 * broad + .65 * medium + .11 * grain)
        crop = stain(np.array((153, 126, 67), np.float32), (209, 178, 107), sections)
        rows = np.sin(292. * (y - .17 * x + .055 * broad) + 2. * medium)
        crop += (1.8 * rows * smoothstep(-.2, .54, mottling))[..., None]
        color = lerp(color, crop, harvested * .94)
    elif name == "Nordlingen":
        color = ground((83, 106, 56), (144, 148, 83))
        fields = woodland_mask(grid, zones["cultivated"], .059 * medium, .051 * broad, grain)
        color = stain(color, (165, 133, 74), .64 * fields)
        # The Albuch's actual relief determines the extent of the stony upper slope.
        exposed = smoothstep(.17, .87, contour + .28 * mottling)
        chips = smoothstep(.03, .76, .58 * grain + .43 * powder)
        scree = stain(np.array((173, 125, 68), np.float32), (213, 182, 128), chips)
        color = lerp(color, scree, exposed * (.76 + .22 * smoothstep(-.4, .45, wash)))
    elif name == "Okehazama":
        color = ground((75, 110, 63), (139, 151, 94))
        hollow = 1. - smoothstep(-.14, .28, contour + .20 * mottling)
        color = stain(color, (66, 104, 67), .66 * hollow)
        shoulder = smoothstep(.22, .89, contour + .23 * mottling)
        color = stain(color, (102, 127, 72), .57 * shoulder)
        fringe = smoothstep(.48, .95, np.abs(y) + .26 * wash)
        forest = np.maximum(.94 * forest, .53 * fringe)
    else:  # Nagashino
        color = ground((94, 123, 66), (158, 150, 85))
        # The fixed stream defines the floodplain axis. Broad uneven fades are in metres,
        # and continue past all ford openings. Unreal owns the shore and approach geometry.
        width, _ = layout["field_m"]
        left, _, right, _ = zones["water"][0]
        distance = np.abs(x - .5 * (left + right) + .048 * broad) * (.5 * width)
        terrace = smoothstep(90., 228., distance + 36. * broad + 17. * mottling)
        fields = woodland_mask(grid, zones["cultivated"], .076 * medium, .069 * broad, grain)
        crop = ground((126, 121, 67), (183, 151, 89))
        color = lerp(color, crop, np.maximum(.61 * terrace, .73 * fields))
        basin = 1. - smoothstep(32., 132., distance + 26. * broad + 19. * mottling)
        sedge = ground((57, 98, 56), (102, 128, 69))
        color = lerp(color, sedge, .90 * basin)
        deposits = (1. - smoothstep(23., 66., distance + 20. * medium)) * smoothstep(.18, .83, wash)
        color = stain(color, (153, 143, 107), .38 * deposits)

    litter = ground((33, 54, 30), (77, 95, 52))
    color = lerp(color, litter, forest * (.95 if name == "Okehazama" else .76))
    flecks = grid.noise(rng, 902, 595)
    grit = grid.noise(rng, 2150, 1150)
    color += (9. * mottling + 5. * powder + (5. + 2.8 * grain) * flecks + 3. * grit)[..., None]
    return color


def northern_ground(name, grid, layout, relief, broad, medium, grain, powder, rng):
    """Grade the surveyed ground; Unreal supplies the water, roads and earthworks."""
    x, y = grid.x, grid.y
    width, height = layout["field_m"]
    zones = layout["zones"]
    wash = .66 * broad + .55 * medium + .16 * grain
    mottling = .53 * medium + .37 * grain + .23 * powder
    warp_x = .054 * medium + .021 * grain
    warp_y = .065 * broad + .019 * grain
    forest = woodland_mask(grid, zones.get("forest", ()), warp_x, warp_y, grain)

    def pigment(low, high):
        return lerp(np.asarray(low, np.float32), np.asarray(high, np.float32),
                    smoothstep(-.73, .78, wash))

    if name == "Lesnaya":
        color = pigment((105, 121, 71), (170, 143, 79))
        fallen_leaves = smoothstep(-.21, .58, wash + .24 * mottling)
        copper = pigment((134, 97, 60), (192, 139, 77))
        color = lerp(color, copper, .76 * fallen_leaves)
        litter = pigment((63, 65, 38), (119, 90, 48))
        color = lerp(color, litter, forest * (.68 + .22 * fallen_leaves))

        # A continuous damp valley follows the fixed stream. Ford gravel,
        # roads and the village yard are supplied by the mapped geometry.
        left, _, right, _ = zones["water"][0]
        bank = np.abs(x - .5 * (left + right)) * (.5 * width)
        damp = 1. - smoothstep(13., 75., bank + 13. * broad + 10. * mottling)
        marsh = woodland_mask(grid, zones["marsh"], warp_x, warp_y, grain)
        color = lerp(color, pigment((74, 91, 61), (112, 121, 71)),
                     np.maximum(.83 * damp, .76 * marsh))
    elif name == "Narva":
        snow = pigment((171, 183, 189), (221, 225, 228))
        frozen_soil = pigment((104, 100, 91), (145, 137, 122))
        scour = smoothstep(.16, .86, .68 * medium + .46 * broad + .32 * grain)
        color = lerp(snow, frozen_soil, .53 * scour)

        # Broad scoured patches around the curtains and the two projections.
        # The intervening wing approaches keep separate areas of snow.
        curtains = ((-.184, -1.29, .137, -.46), (-.164, .45, .126, 1.31))
        projections = ((-.166, -.361, .158, -.067), (-.170, .067, .163, .359))
        churn = woodland_mask(grid, curtains + projections, warp_x * .56, warp_y * .4, grain)
        exposed = smoothstep(-.43, .52, mottling + .22 * broad)
        color = lerp(color, frozen_soil, churn * (.49 + .43 * exposed))

        # Interpolate the surveyed reaches into continuous banks and stretch
        # the last reach to its east outlet. Dirt extends landward in irregular
        # patches. Water and shoreline heights come from the landscape mesh.
        reaches = sorted(zones["water"], key=lambda reach: reach[1])
        stations = [.5 * (low + high) for _, low, _, high in reaches]
        at_y = y[:, :1]
        west = np.interp(at_y, stations + [-.349],
                         [left for left, _, _, _ in reaches] + [1.035]).astype(np.float32)
        east = np.interp(at_y, stations, [right for _, _, right, _ in reaches]).astype(np.float32)
        west_distance = (west - x) * (.5 * width)
        east_distance = (x - east) * (.5 * width)
        distance = np.maximum(west_distance, east_distance)
        fringe = 1. - smoothstep(2., 58., distance + 11. * medium + 7. * grain)
        fringe *= 1. - smoothstep(-.387, -.31, y + .021 * medium)
        color = lerp(color, frozen_soil, fringe * (.62 + .28 * exposed))
    else:  # Poltava
        color = pigment((133, 137, 78), (192, 166, 97))
        # Scattered dry swards, with a quiet margin around the rendered road.
        dry = smoothstep(-.27, .61, .58 * broad + .71 * medium + .21 * grain)
        _, low, road_end, high = zones["road"][0]
        clearance = np.abs(y - (low + high) * .5) * (.5 * height)
        verge = np.maximum(smoothstep(12., 37., clearance),
                           smoothstep(road_end, road_end + .09, x))
        color = lerp(color, pigment((167, 130, 73), (208, 170, 97)), .72 * dry * verge)
        color = lerp(color, pigment((67, 87, 47), (110, 117, 61)), .76 * forest)

        # Diffuse wear around separate works, tapering into their firing gaps.
        # These are stain envelopes around the front line and transverse line,
        # not the footprints of the individual banks.
        forward = tuple((cx - .083, -.140, cx + .083, .137)
                        for cx in (-.335, -.175, -.015, .145))
        transverse = tuple((.214, cy - .096, .433, cy + .096)
                           for cy in (-.525, -.315, -.105, .105, .315, .525))
        apron = woodland_mask(grid, forward + transverse, warp_x * .43, warp_y * .39, grain)
        wear = smoothstep(-.60, .46, .74 * medium + .58 * grain)
        ash = pigment((133, 112, 88), (176, 147, 118))
        color = lerp(color, ash, apron * (.63 + .31 * wear))

    # Reuse the surveyed hill gradients for slope detail at every zoom.
    dy, dx = np.gradient(relief, height / (relief.shape[0] - 1), width / (relief.shape[1] - 1))
    light = np.asarray(Image.fromarray(-.74 * dx - .46 * dy).resize(grid.size, Image.Resampling.BILINEAR))
    color += np.clip(27. * light, -11., 11.)[..., None]
    fine = grid.noise(rng, 1210, 675)
    grit = grid.noise(rng, 2250, 1130)
    color += (7.5 * mottling + 3.2 * powder + (3.4 + 1.9 * grain) * fine + 1.8 * grit)[..., None]
    return color


NAPOLEONIC_GROUND = {"Austerlitz", "Borodino", "Waterloo", "Wachau", "Marengo"}


def napoleonic_ground(name, grid, layout, elevation, contour, broad, medium, grain, powder, rng, brush):
    """Grade the surveyed relief and soften field boundaries around the scene geometry."""
    x, y = grid.x, grid.y
    width, height = layout["field_m"]
    zones = layout["zones"]
    wash = .68 * broad + .39 * medium + .16 * grain
    sward = .60 * medium + .48 * grain + .20 * powder
    warp_x = .046 * medium + .025 * grain
    warp_y = .047 * broad + .025 * grain
    forest = woodland_mask(grid, zones.get("forest", ()), warp_x, warp_y, grain)
    water = region_mask(grid, zones.get("water", ()), warp_x, warp_y, .115)
    marsh = region_mask(grid, zones.get("marsh", ()), warp_x, warp_y, .075)
    damp = np.maximum(water, marsh)
    road = region_mask(grid, zones.get("road", ()), warp_x * .14, warp_y * .14, .035)
    open_ground = 1. - np.maximum.reduce((forest, damp, road))

    def pigment(low, high):
        return lerp(np.asarray(low, np.float32), np.asarray(high, np.float32),
                    smoothstep(-.75, .75, wash))

    if name == "Austerlitz":
        turf = pigment((95, 116, 88), (151, 155, 121))
        frost = pigment((155, 174, 180), (206, 214, 219))
        # Frost breaks up on the Pratzen shoulders and thins down into the Goldbach valley.
        crest = smoothstep(.12, .81, contour + .23 * wash + .10 * medium)
        silver = smoothstep(-.03, .81, wash + .23 * medium)
        color = lerp(turf, frost, np.maximum(crest * (.71 + .16 * wash), .56 * silver) * (1. - .94 * damp))
        color = lerp(color, pigment((69, 91, 73), (108, 127, 91)), damp * .83)
    elif name == "Borodino":
        meadow = pigment((105, 124, 72), (154, 153, 87))
        # Keep the painted corner crops and the broad unploughed middle legible.
        # Low-pass the source prior to grading so the old fine diagonal furrows recede.
        with Image.open(brush) as source:
            painting = source.convert("RGB").resize(grid.size, Image.Resampling.LANCZOS)
        painting = painting.filter(ImageFilter.GaussianBlur(radius=grid.size[0] / 830.))
        planted = np.asarray(painting, dtype=np.float32)
        color = .42 * meadow + .58 * planted * np.asarray((.94, 1.02, 1.06), np.float32)
        # Broad broken shoulders on the battery ridge and around the two detached works.
        soil = smoothstep(.25, .79, contour + .23 * wash + .25 * sward)
        works = woodland_mask(grid, ((-.19, -.58, .08, -.26), (-.18, -.26, .18, .24),
                                      (-.22, .30, .05, .58)), warp_x, warp_y, grain)
        color = lerp(color, pigment((128, 94, 65), (166, 124, 86)),
                     np.maximum(.83 * soil, .75 * works))
        color = lerp(color, pigment((72, 92, 63), (110, 125, 76)), damp * .73)
    else:
        parcels = zones["cultivated"]
        if name == "Waterloo":
            color = pigment((70, 97, 60), (140, 153, 84))
            sodden = smoothstep(.04, .74, .73 * sward - .58 * wash - .16 * contour)
            color = lerp(color, pigment((55, 75, 47), (94, 117, 67)), .63 * sodden)
            # Merged grassy edges surround the existing farm clusters.
            parcels = parcels + [(-.91, -.91, -.42, -.63), (.02, -.89, .225, -.53),
                                 (.39, -.78, .93, -.34), (.40, .16, .93, .41),
                                 (.41, .56, .93, .87), (-.99, .77, -.53, 1.)]
            crops = ((146, 127, 76), (126, 128, 69), (122, 125, 73), (96, 123, 64))
        elif name == "Wachau":
            color = pigment((101, 116, 73), (153, 146, 90))
            shoulder = smoothstep(.29, .79, contour + .21 * sward)
            color = lerp(color, pigment((120, 115, 77), (161, 147, 101)), .56 * shoulder)
            crops = ((160, 145, 95), (178, 153, 103), (153, 137, 87), (178, 153, 101))
        else:
            color = pigment((123, 130, 77), (175, 150, 87))
            # The west plots stay green where the irrigation reaches them. The
            # light intervening soil and east field form a warmer, drier plain.
            irrigated = woodland_mask(grid, ((-.99, .07, -.46, .42), (-.99, .42, -.39, .87)),
                                      warp_x, warp_y, grain)
            color = lerp(color, pigment((82, 110, 63), (123, 143, 71)), .68 * irrigated)
            crops = ((94, 127, 63), (123, 126, 66), (141, 130, 76), (155, 139, 86),
                     (130, 126, 71), (174, 140, 84), (166, 139, 84))
        for index, parcel in enumerate(parcels):
            # Meter-scale clods and stubble vary within each field. Very low
            # contrast vine rows are confined to two of Marengo's planted plots.
            mask = region_mask(grid, [parcel], warp_x, warp_y, .055) * open_ground
            crop = np.asarray(crops[index % len(crops)], np.float32) + (9. * wash + 5.5 * sward)[..., None]
            if name == "Marengo" and index in (0, 2):
                rows = np.sin((y + .13 * x) * 377. + .53 * medium)
                crop += (2.1 * rows * smoothstep(-.48, .46, .74 * medium + .24 * grain))[..., None]
            color = lerp(color, crop, mask * (.78 + .13 * sward))

    wood = pigment((64, 86, 51), (106, 117, 73))
    if name == "Borodino":
        wood *= .96
    color = lerp(color, wood, forest * (.88 + .10 * sward))

    dy, dx = np.gradient(elevation, height / (elevation.shape[0] - 1), width / (elevation.shape[1] - 1))
    light = np.asarray(Image.fromarray(-.74 * dx - .46 * dy).resize(grid.size, Image.Resampling.BILINEAR))
    fine = grid.noise(rng, 1260, 710)
    grit = grid.noise(rng, 2270, 1170)
    color += (np.clip(26. * light, -9., 9.) + 7. * sward + 2.7 * powder +
              (2.2 + 1.1 * grain) * fine + 1.4 * grit)[..., None]
    return color


def bake(name, recipe, layout, art=None, brush=None):
    grid = SurveyGrid(ATLAS_SIZE)
    palette, count, heading, offset = recipe
    seed = int.from_bytes(blake2b(name.encode("ascii"), digest_size=8).digest(), "little")
    rng = np.random.default_rng(seed)
    broad = grid.noise(rng, 7, 5)
    medium = grid.noise(rng, 24, 16)
    grain = grid.noise(rng, 118, 79)
    powder = grid.noise(rng, 480, 280)
    zones = layout["zones"]
    elevation = np.array(layout["elevation_m"], dtype=np.float32)
    if name in {"Lesnaya", "Narva", "Poltava"}:
        color = northern_ground(name, grid, layout, elevation, broad, medium, grain, powder, rng)
        return Image.fromarray(np.clip(np.rint(color), 0, 255).astype(np.uint8))
    contour = np.asarray(Image.fromarray(elevation).resize(grid.size, Image.Resampling.BICUBIC))
    contour = contour / max(float(np.max(np.abs(elevation))), 1.)
    if name in NAPOLEONIC_GROUND:
        color = napoleonic_ground(name, grid, layout, elevation, contour, broad, medium, grain, powder, rng, brush)
        return Image.fromarray(np.clip(np.rint(color), 0, 255).astype(np.uint8))
    if name in EARLY_MODERN_GROUND:
        color = early_modern_ground(name, grid, layout, contour, broad, medium, grain, powder, rng)
        return Image.fromarray(np.clip(np.rint(color), 0, 255).astype(np.uint8))
    warp_x = .022 * medium + .013 * grain
    warp_y = .025 * broad + .010 * powder
    forest = woodland_mask(grid, zones.get("forest", []), warp_x, warp_y, grain)
    if name in LATE_MEDIEVAL:
        color = medieval_ground(name, grid, zones, contour, broad, medium, grain, powder, forest, rng)
        return Image.fromarray(np.clip(np.rint(color), 0, 255).astype(np.uint8))

    width, height = layout["field_m"]
    dy, dx = np.gradient(elevation, height / (elevation.shape[0] - 1), width / (elevation.shape[1] - 1))
    slope = np.asarray(Image.fromarray(np.hypot(dx, dy)).resize(grid.size, Image.Resampling.BILINEAR))
    rock = smoothstep(.08, .41, slope + .047 * medium + .024 * grain)
    land = smoothstep(-.92, .94, .63 * broad + .30 * medium + .24 * grain + .30 * contour)
    color = lerp(np.array(palette.low, dtype=np.float32), np.array(palette.high, dtype=np.float32), land)
    if art is not None:
        with Image.open(art) as image:
            painted = np.asarray(image.convert("RGB").resize(grid.size, Image.Resampling.LANCZOS))
            color = lerp(color, painted, .60 * np.ones_like(grid.x))

    marsh = region_mask(grid, zones.get("marsh", []), warp_x, warp_y, .046)
    # Crossings and their connecting road use fixed world metres even if the atlas is stretched.
    # Let their geometry carry the visible banks and verge on maps with a crossing strip.
    water_areas = [] if layout["fixed_crossings"] else zones.get("water", [])
    road_areas = [] if layout["fixed_crossings"] else zones.get("road", [])
    water = region_mask(grid, water_areas, warp_x * .27, warp_y * .27, .037)
    road = region_mask(grid, road_areas, warp_x * .19, warp_y * .19, .016)
    sheltered = np.maximum.reduce([forest, marsh, water, road, rock])
    if art:
        row_contrast = 2.3 if name == "Sekigahara" else 5.6
    else:
        row_contrast = 0.0 if name == "Alesia" else 2.2
    color = lay_fields(grid, color, rng, palette, count, heading, medium, grain, zones, sheltered,
                       art is not None, row_contrast)

    if name in {"Hydaspes", "Granicus"}:
        color = river_soil(grid, color, layout, medium, grain, powder)
    elif name in {"Gaugamela", "Cannae"}:
        color = dry_plain(grid, color, name == "Cannae", medium, grain, powder)
    elif name in {"Kalka", "Dorylaeum"}:
        color = ford_valley(grid, color, layout, name == "Dorylaeum", medium, grain, powder)
    elif name == "Hastings":
        # Follow the exported Senlac ridge, exposing weathered soil on its upper slopes.
        brushwood = .51 * medium + .40 * grain + .22 * powder
        crest = smoothstep(.34, .87, contour + .36 * brushwood)
        shade = smoothstep(.44, .98, np.abs(grid.y) + .34 * brushwood)
        color = lerp(color, np.array((72, 93, 52), np.float32), .52 * shade)
        earth = np.array((179, 150, 94), np.float32) + (18. * brushwood)[..., None]
        color = lerp(color, earth, crest * smoothstep(-.75, .35, brushwood) * .88)

    # The soft ground tone under the trees follows the playable groves and their irregular edges.
    wood = np.array(palette.low, dtype=np.float32) * .81 + np.array((0., 3., 3.), dtype=np.float32)
    if palette == SNOW:
        wood = np.array((119., 141., 141.), dtype=np.float32)
    if art:
        litter = wood + (7. * grain + 5. * medium + 3.8 * powder)[..., None]
        color = lerp(color, litter, forest * .50)
    else:
        canopy = smoothstep(-.30, .68, .68 * grain + .32 * medium)
        litter = wood * .80 + (17. * canopy + 8. * powder)[..., None]
        color = lerp(color, litter, forest * .71)
    bog = np.array((91., 114., 82.), dtype=np.float32) + (12. * medium + 6. * grain)[..., None]
    color = lerp(color, bog, np.maximum(marsh * .63, water * .45))

    stone = np.array((148., 140., 114.) if palette != SNOW else (153., 164., 163.), dtype=np.float32)
    scatter = stone + (8.5 * medium + 8.0 * grain + 5.7 * powder)[..., None]
    color = lerp(color, scatter, rock * (.76 if name == "Thermopylae" else .37))
    color += np.array(offset, dtype=np.float32) + (3.8 * grain + 2.3 * powder)[..., None]
    # Bake real extra detail at the atlas resolution. Keep snow/ice smoother, and
    # give rock and exposed soil finer variation than the forest carpet.
    fine = grid.noise(rng, 1460, 780)
    grit = grid.noise(rng, 2260, 1150)
    gain = 1.35 if palette == SNOW else 2.15
    detail = (gain + .50 * powder + .8 * rock - .35 * forest) * fine + .75 * grit
    color += detail[..., None]
    if name in {"Hydaspes", "Hastings", "Kalka", "Dorylaeum", "Peipus"}:
        # The Borodino brush still carries fine diagonal furrows at the corners.
        flecks = grid.noise(rng, 846, 515)
        color += (flecks * (4.8 + 1.5 * grain) + 2.4 * powder)[..., None]
    elif brush is not None and not art:
        weight = .24 if palette == SNOW else .68
        color += (weight * ground_brush(brush, seed, grid.size))[..., None]
    if name == "Peipus":
        color = frozen_lake(grid, color, width, rng, broad, medium, grain)
    elif name == "Sekigahara":
        # Keep the original painted field composition and softly grade relief into its colours.
        wash = .44 * medium + .36 * grain + .20 * broad
        floor = 1. - smoothstep(.04, .39, contour + .16 * wash)
        shoulders = smoothstep(.21, .64, contour + .14 * wash)
        color += floor[..., None] * np.array((6., 3., -2.), np.float32)
        color += shoulders[..., None] * np.array((-9., -5., -4.), np.float32)
    return Image.fromarray(np.clip(np.rint(color), 0, 255).astype(np.uint8))


def main():
    project = Path(__file__).resolve().parent.parent
    expected = SURVEYS.keys()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--battle-cli", type=Path, required=True)
    parser.add_argument("--out", type=Path, default=project / "SourceAssets/Terrain/SurveyMaps")
    parser.add_argument("--only", choices=sorted(expected), nargs="+")
    args = parser.parse_args()
    source = project / "Plugins/RegimentBattle/Source/RegimentBattleRuntime/Private/RegimentMissionPreset.cpp"
    table = source.read_text(encoding="utf-8").split("PresetTerrains[] =")[1].split("};")[0]
    keys = set(re.findall(r'MarchTerrain::\w+,\s*TEXT\("([^"]+)"\)', table))
    core = (project.parent.parent / "BattleCore/include/battle/MarchMission.h").read_text(encoding="utf-8")
    order = [value.strip() for value in core.split("enum class MarchTerrain {")[1].split("}")[0].split(",")]
    # Only explicitly listed terrains may omit the offline survey atlas.
    catalogue = expected | {"AntiqueFortress", "Palaepaphos", "SinenaBridge", "EasternDaykan", "ThirdOutpost"}
    if keys != catalogue or set(order) != catalogue:
        raise ValueError(f"Terrain palette coverage differs from the mission catalogue: "
                         f"{(keys ^ catalogue) | (set(order) ^ catalogue)}")

    fields = {}
    for path in sorted((project / "Content/Battle/HistoricalPresets").glob("*.json")):
        preset = json.loads(path.read_text(encoding="utf-8-sig"))
        if preset.get("field"):
            fields.setdefault(preset["terrain"], preset["field"])

    args.out.mkdir(parents=True, exist_ok=True)
    maps = args.only or list(SURVEYS)
    brush = project / "SourceAssets/Terrain/T_Survey_Borodino_Albedo.png"
    for name in maps:
        destination = args.out / f"T_Survey_{name}_Albedo.png"
        field = fields.get(name, {"width_m": 680, "height_m": 450})
        result = subprocess.run([
            str(args.battle_cli.resolve()), "survey-layout", "--terrain", str(order.index(name)),
            "--width", str(field["width_m"]), "--height", str(field["height_m"]),
        ], check=True, capture_output=True, text=True)
        art = project / "SourceAssets/Terrain/T_Survey_Sekigahara_Original.png" if name == "Sekigahara" else None
        bake(name, SURVEYS[name], json.loads(result.stdout), art, brush).save(
            destination, compress_level=5)
        print(f"{name}: {field['width_m']} x {field['height_m']} m, {ATLAS_SIZE[0]} x {ATLAS_SIZE[1]} px", flush=True)


if __name__ == "__main__":
    main()
