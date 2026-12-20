"""Sample the material generators' cloud opacity on CPU. Requires NumPy and Pillow.

Generate and pass the project mask PNG. For a baseline, pass the stock mask
export with --srgb and run against the corresponding generator revision.
This models bilinear wrapping and averaged mips. Use Unreal to verify GPU output.
"""

import argparse
import ast
from operator import add, mul, neg, sub, truediv
from pathlib import Path
import re

import numpy as np
from PIL import Image


SCRIPTS = Path(__file__).resolve().parent
TIMES = (0, 27, 119, 367, 900, 1813, 3600)


def shader_source(filename, variable):
    source = ast.parse((SCRIPTS / filename).read_text(encoding="utf-8-sig"))
    return next(ast.literal_eval(node.value) for node in source.body
                if isinstance(node, ast.Assign) and isinstance(node.targets[0], ast.Name)
                and node.targets[0].id == variable)


def shader_assignments(shader):
    shader = re.sub(r"//[^\n]*", "", shader)
    for lhs, rhs in re.findall(r"(?:float[234]? )?(\w+(?:\.\w+)?)\s*=\s*([^;]+);", shader):
        yield lhs, ast.parse(" ".join(rhs.split()), mode="eval").body


OPERATORS = {ast.Add: add, ast.Mult: mul, ast.Sub: sub, ast.Div: truediv}


def arithmetic(node, context):
    """Evaluate the arithmetic subset used by the HLSL cloud projections."""
    match node:
        case ast.Constant(value=value) if isinstance(value, (int, float)):
            return value
        case ast.Name(id=name):
            return context[name]
        case ast.UnaryOp(op=ast.USub(), operand=operand):
            return neg(arithmetic(operand, context))
        case ast.BinOp(left=a, op=op, right=b) if type(op) in OPERATORS:
            return OPERATORS[type(op)](arithmetic(a, context), arithmetic(b, context))
        case ast.Attribute(value=source, attr=channels):
            indices = ["xyzw".index(c) if c in "xyzw" else "rgba".index(c) for c in channels]
            return arithmetic(source, context)[..., indices]
        case ast.Call(func=ast.Name(id=name), args=args, keywords=[]) if callable(context[name]):
            return context[name](*(arithmetic(arg, context) for arg in args))
        case _:
            raise ValueError(f"Unsupported cloud projection expression: {ast.unparse(node)}")


def vec(x, y):
    return np.concatenate(np.broadcast_arrays(np.atleast_1d(x), np.atleast_1d(y)), axis=-1)


def smoothstep(start, stop, value):
    t = np.clip((value - start) / (stop - start), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def sample(mask, uv):
    pixels = uv * mask.shape[::-1] - .5
    lower = np.floor(pixels).astype(int)
    dx, dy = np.moveaxis(pixels - lower, -1, 0)
    x, y = np.moveaxis(lower, -1, 0)

    def at(i, j):
        return mask[j % mask.shape[0], i % mask.shape[1]]

    return ((1 - dy) * ((1 - dx) * at(x, y) + dx * at(x + 1, y))
            + dy * ((1 - dx) * at(x, y + 1) + dx * at(x + 1, y + 1)))[..., None]


def evaluate(assignments, mask, **inputs):
    def texture_sample(image, sampler, uv, mip=0):
        factor = 2 ** int(mip)
        if factor > 1:
            height, width = image.shape
            image = image.reshape(height // factor, factor, width // factor, factor).mean(axis=(1, 3))
        return sample(image, uv)

    context = dict(inputs, CloudMask=mask, CloudMaskSampler=None, float2=vec, abs=np.abs,
                   dot=lambda a, b: np.sum(a * b, axis=-1, keepdims=True),
                   frac=lambda x: x - np.floor(x), lerp=lambda a, b, t: a + (b - a) * t,
                   smoothstep=smoothstep, Texture2DSample=texture_sample,
                   Texture2DSampleLevel=texture_sample,
                   saturate=lambda x: np.clip(x, 0, 1))
    for name, expr in assignments:
        value = arithmetic(expr, context)
        variable, _, component = name.partition(".")
        if component:
            index = "xyzw".index(component)
            context[variable][..., index:index + 1] = value
        else:
            context[variable] = value
    return context


def read_profiles():
    board = (SCRIPTS.parent / "Plugins/RegimentBattle/Source/RegimentBattleRuntime/Private"
             / "RegimentMarchBoard.cpp")
    source = board.read_text(encoding="utf-8")
    declared = set(re.findall(r"\bFRegimentSkyProfile\s+(\w+)\s*(?:=\s*)?\{", source))
    profiles = re.findall(r"FRegimentSkyProfile (\w+)\{[^\n]*\n[^\n]*\n\s*\{[^{}]+\},\s*\{([^{}]+)\}", source)
    missing = declared.difference(name for name, _ in profiles)
    if missing:
        raise ValueError(f"Could not read sky profiles from {board}: {', '.join(sorted(missing))}")
    if not profiles:
        raise ValueError(f"No sky profiles read from {board}")
    return {name: np.array([float(x.strip().rstrip("f")) for x in layout.split(",")])
            for name, layout in profiles}


def check_sky(mask):
    source = shader_source("PrepareRegimentSky.py", "SKY_COLOR")
    assignments = list(shader_assignments(source.split("if (Ray.z > 0.0)", 1)[1].split("float Edge", 1)[0]))
    generator = (SCRIPTS / "PrepareRegimentSky.py").read_text(encoding="utf-8")
    cloud_wind = np.array(ast.literal_eval(re.search(r'"CloudWind",\s*(\([^)]+\))', generator)[1]))
    elevation = np.linspace(0, 90, 91)
    bearing = np.radians(np.linspace(0, 360, 361))[None, :]
    altitude = np.radians(elevation[:, None])
    ray = np.stack(np.broadcast_arrays(np.cos(altitude) * np.cos(bearing),
                                       np.cos(altitude) * np.sin(bearing),
                                       np.sin(altitude)), axis=-1)
    failures = []
    for name, layout in read_profiles().items():
        samples = []
        quadrant_min = 1.0
        quadrant_max = 0.0
        aperture_min = 1.0
        for seconds in TIMES:
            result = evaluate(assignments, mask, Ray=ray, Height=ray[..., 2:], CloudLayout=layout,
                              CloudWind=cloud_wind, Seconds=seconds)["Amount"][..., 0]
            if not np.allclose(result[:, 0], result[:, -1], atol=1e-6) or np.any(result[0] != 0):
                raise AssertionError(f"{name}: seam or abrupt horizon at {seconds}s")
            for low, high in ((6, 27), (27, 52), (52, 72)):
                for start in range(0, 360, 90):
                    fraction = np.mean(result[low:high, start:start + 90] > .20)
                    quadrant_min = min(quadrant_min, fraction)
                    quadrant_max = max(quadrant_max, fraction)
            aperture_min = min(aperture_min, np.mean(result[70:88, :-1] > .20))
            samples.append(result)
        movement = np.mean(np.abs(samples[1] - samples[0]))
        print(f"{name:10}: directional patch fraction {quadrant_min:.0%} to {quadrant_max:.0%}, "
              f"overhead minimum {aperture_min:.0%}, 27s opacity change {movement:.3f}")
        if quadrant_min < .06 or quadrant_max > .97 or aperture_min < .05 or movement < .035:
            failures.append(name)
    return [f"Unbalanced or static clouds in {', '.join(failures)}"] if failures else []


def check_ground(mask):
    assignments = list(shader_assignments(shader_source("PrepareRegimentCloudShadow.py", "SHADE")))
    # 3.2 km of terrain with 800 m regions. Shift the survey origin and time
    # so a mask that only covers one part of the battlefield cannot pass.
    field = np.arange(-160000, 160000, 1250)
    world = np.stack(np.meshgrid(field, field), axis=-1)
    checks = []
    samples = []
    for dx, dy in ((0, 0), (58100, -238100), (-242500, 56800)):
        for seconds in TIMES:
            projection = evaluate(assignments, mask, World=world + (dx, dy), Seconds=seconds)["Coverage"][..., 0]
            regions = projection.reshape(4, 64, 4, 64)
            checks.extend(regions.mean(axis=(1, 3)).ravel())
            samples.append(projection)
    mean = np.mean(checks)
    span = min(checks), max(checks)
    movement = np.mean(np.abs(samples[1] - samples[0]))
    contrast = np.std(samples[0])
    changes = [np.mean(np.abs(np.diff(samples[0], axis=axis))) for axis in (0, 1)]
    ripple = max(changes)
    anisotropy = ripple / max(1e-8, min(changes))
    print(f"Ground: mean {mean:.3f}, regional means {span[0]:.3f} to {span[1]:.3f}, "
          f"27s change {movement:.3f}, contrast {contrast:.3f}, 12.5m change {ripple:.3f}, "
          f"axis change ratio {anisotropy:.2f}")
    areas = []
    for width, center_y in ((79000, 0), (82000, 32000), (82000, -32000)):
        board = np.stack(np.meshgrid(np.linspace(-width / 2, width / 2, 128),
                                     np.linspace(-26750, 26750, 128) + center_y), axis=-1)
        for seconds in TIMES:
            projection = evaluate(assignments, mask, World=board, Seconds=seconds)["Coverage"][..., 0]
            quadrants = projection.reshape(2, 64, 2, 64).mean(axis=(1, 3))
            areas.extend(quadrants.ravel())
    print(f"Battlefield: quadrant means {min(areas):.3f} to {max(areas):.3f}")
    failures = []
    if not (.24 <= mean <= .30 and span[0] >= .14 and span[1] <= .42
            and .10 < movement < .43 and .22 < contrast < .48 and .012 < ripple < .14
            and anisotropy < 1.4):
        failures.append("Ground coverage, contrast, scale or movement outside target")
    if min(areas) < .055 or max(areas) > .58:
        failures.append("A battlefield quadrant lacks shade or clear patches")
    return failures


def check_tile_edges(mask):
    for axis in (0, 1):
        tile = np.moveaxis(mask, axis, 0)
        edge_change = np.sqrt(np.mean((tile[0] - tile[-1]) ** 2))
        interior_change = np.sqrt(np.mean(np.diff(tile, axis=0) ** 2))
        if edge_change > 2 * interior_change:
            return ["Density has a discontinuity across a tile border"]
    return []


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mask", type=Path)
    parser.add_argument("--srgb", action="store_true", help="decode legacy sRGB mask samples to linear")
    args = parser.parse_args()
    mask = np.asarray(Image.open(args.mask).getchannel(0), dtype=float) / 255.0
    if args.srgb:
        mask = np.where(mask <= .04045, mask / 12.92, ((mask + .055) / 1.055) ** 2.4)
    failures = check_sky(mask) + check_ground(mask) + check_tile_edges(mask)
    if failures:
        raise SystemExit("\n".join(failures))


if __name__ == "__main__":
    main()
