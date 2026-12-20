"""Bake and import the scalar density shared by the sky and its ground shadows."""

import argparse
from math import cos, sin, tau
from pathlib import Path
from random import Random
from struct import pack
from zlib import compress, crc32


NAME = "T_RegimentCloudDensity"
SIZE = 512
REVISION = "1"


def gradient_noise(period, random):
    """Make a continuous gradient field with a period of one in both axes."""
    angles = [random.random() * tau for _ in range(period * period)]
    gradients = [(cos(angle), sin(angle)) for angle in angles]

    def fade(t):
        return t * t * t * (t * (t * 6 - 15) + 10)

    def noise(u, v):
        u, v = u * period, v * period
        x, y = int(u // 1), int(v // 1)
        dx, dy = u - x, v - y
        x0, x1 = x % period, (x + 1) % period
        row0, row1 = y % period * period, (y + 1) % period * period
        gx00, gy00 = gradients[row0 + x0]
        gx10, gy10 = gradients[row0 + x1]
        gx01, gy01 = gradients[row1 + x0]
        gx11, gy11 = gradients[row1 + x1]
        a = gx00 * dx + gy00 * dy
        b = gx10 * (dx - 1) + gy10 * dy
        c = gx01 * dx + gy01 * (dy - 1)
        d = gx11 * (dx - 1) + gy11 * (dy - 1)
        s, t = fade(dx), fade(dy)
        return (a + s * (b - a)) * (1 - t) + (c + s * (d - c)) * t

    return noise


def write_mask(destination):
    random = Random(53891)
    warp_x = gradient_noise(6, random)
    warp_y = gradient_noise(6, random)
    # Broad groups with smaller billows and fine detail on their edges.
    layers = [(gradient_noise(frequency, random), weight) for frequency, weight in
              ((7, 1.0), (12, .56), (23, .31), (46, .14), (83, .06))]
    density = []
    for y in range(SIZE):
        v = (y + .5) / SIZE
        for x in range(SIZE):
            u = (x + .5) / SIZE
            a = u + .072 * warp_x(u, v)
            b = v + .072 * warp_y(u, v)
            density.append(sum(weight * noise(a, b) for noise, weight in layers))
    mean = sum(density) / len(density)
    deviation = (sum((value - mean) ** 2 for value in density) / len(density)) ** .5
    scale = .155 / deviation
    pixels = bytes(round(255 * min(1., max(0., .43 + (value - mean) * scale))) for value in density)

    # Use the standard library so Unreal's bundled Python can generate the
    # eight-bit grayscale PNG without installing packages into the Editor.
    def chunk(tag, data):
        return pack(">I", len(data)) + tag + data + pack(">I", crc32(tag + data))

    rows = b"".join(b"\0" + pixels[i:i + SIZE] for i in range(0, len(pixels), SIZE))
    destination.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", pack(">IIBBBBB", SIZE, SIZE, 8, 0, 0, 0, 0))
                            + chunk(b"IDAT", compress(rows, 9)) + chunk(b"IEND", b""))


def prepare_texture():
    import unreal

    from PrepareRegimentTerrainMaterials import ASSETS, DIRECTORY, TOOLS

    path = f"{DIRECTORY}/{NAME}"
    texture = ASSETS.load_asset(path) if ASSETS.does_asset_exist(path) else None
    # Keep a project-relative PNG source that the normal texture reimport can use.
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    source = project / "Intermediate" / "RegimentCloudDensity" / f"{NAME}.png"
    current = texture and ASSETS.get_metadata_tag(texture, "RegimentCloudDensityRevision") == REVISION
    if not current or not source.is_file():
        source.parent.mkdir(parents=True, exist_ok=True)
        write_mask(source)
    if current:
        return texture

    task = unreal.AssetImportTask()
    for key, value in {
        "filename": str(source), "destination_path": DIRECTORY, "automated": True,
        "replace_existing": True, "save": False, "factory": unreal.TextureFactory(),
    }.items():
        task.set_editor_property(key, value)
    TOOLS.import_asset_tasks([task])

    texture = next((asset for asset in task.get_objects()
                    if isinstance(asset, unreal.Texture2D) and asset.get_path_name() == f"{path}.{NAME}"), None)
    if texture is None:
        raise RuntimeError(f"Could not import {path}")
    if (texture.blueprint_get_size_x(), texture.blueprint_get_size_y()) != (SIZE, SIZE):
        raise RuntimeError(f"Unexpected density mask dimensions at {path}")
    for key, value in {
        "srgb": False,
        "compression_settings": unreal.TextureCompressionSettings.TC_GRAYSCALE,
        "mip_gen_settings": unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE,
        "address_x": unreal.TextureAddress.TA_WRAP, "address_y": unreal.TextureAddress.TA_WRAP,
    }.items():
        texture.set_editor_property(key, value)
    ASSETS.set_metadata_tag(texture, "RegimentCloudDensityRevision", REVISION)
    if not ASSETS.save_loaded_asset(texture):
        raise RuntimeError(f"Could not save {path}")
    return texture


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    write_mask(parser.parse_args().destination)
