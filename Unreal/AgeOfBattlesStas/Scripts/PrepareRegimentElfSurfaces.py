"""Bake the Elven Houses surface atlas and material with Unreal's pythonscript commandlet."""

import math
from pathlib import Path
import struct
import tempfile
import zlib


MATERIALS = "/Game/Battle/Materials"
ATLAS_NAME = "T_RegimentElfSurfaces"
MATERIAL_NAME = "M_RegimentElfSurfaces"
ATLAS_REVISION = "1"
GRAPH_REVISION = "[Elven Houses surfaces 1]"
QUADRANT = 1024
PADDING = 128
TILE = QUADRANT - 2 * PADDING
SIZE = 2 * QUADRANT
TAU = math.tau

# The quadrant order also defines the profile held in the mesh's second UV channel.
# R is a tint multiplier, G is roughness and BA are signed tangent normal components.
SURFACE_SHADER = """
float Profile = round(Surface.x);
float2 Quadrant = float2(fmod(Profile, 2.0), floor(Profile * .5));
float2 AtlasUV = Quadrant * .5 + .0625 + frac(UV) * .375;
float2 DX = ddx(UV) * .375;
float2 DY = ddy(UV) * .375;
float4 Packed = Texture2DSampleGrad(Atlas, AtlasSampler, AtlasUV, DX, DY);
// Flatten before the gradient footprint can cross the atlas's 128px gutters.
float Footprint = 2048.0 * max(length(DX), length(DY));
float Detail = 1.0 - smoothstep(25.0, 76.0, Footprint);
float4 Average = Profile == 0 ? float4(.72, .43, .5, .5)
    : Profile == 1 ? float4(.54, .53, .5, .5)
    : Profile == 2 ? float4(.72, .86, .5, .5) : float4(.72, .36, .5, .5);
Packed = lerp(Average, Packed, Detail);
float3 Color = Profile == 0 ? float3(.66, .40, .15)
    : Profile == 1 ? float3(.41, .40, .37)
    : Profile == 2 ? float3(.43, .13, .047) : float3(.70, .72, .73);
Color *= Tint * lerp(.24, 1.28, Packed.r);
Color = lerp(Color, lerp(Color, dot(Color, float3(.30, .59, .11)).xxx, .38) * .78, Surface.y);
SurfaceRoughness = Packed.g;
SurfaceMetallic = (Profile == 0 ? .79 : Profile == 1 ? .70 : Profile == 2 ? 0.0 : .88)
    * lerp(1.0, .70, Surface.y);
float2 XY = Packed.ba * 2.0 - 1.0;
SurfaceNormal = float3(XY, sqrt(saturate(1.0 - dot(XY, XY))));
return Color;
"""


def byte(value):
    return max(0, min(255, round(255 * value)))


def pack(tint, roughness, normal_x, normal_y):
    return bytes((byte(tint), byte(roughness), byte(.5 + .5 * normal_x), byte(.5 + .5 * normal_y)))


def grain(x, y):
    seed = (x * 0x7F4A7C15 + y * 0x6C8E9CF5) & 0xFFFFFFFF
    seed = ((seed ^ (seed >> 16)) * 0x45D9F3B) & 0xFFFFFFFF
    return ((seed ^ (seed >> 16)) & 0xFFFF) / 65535 - .5


def gold_tile(u, v, noise):
    # Overlapping hammer marks and small polished flecks on a satin ground.
    warp = .48 * math.sin(TAU * (3 * u + 2 * v))
    x = TAU * (42 * u + 13 * v) + warp
    y = TAU * (33 * v - 11 * u) - warp
    tool = math.sin(x) * math.cos(y)
    cloud = math.sin(TAU * (7 * u - 5 * v)) * math.sin(TAU * (3 * v + u))
    fleck = max(0.0, noise - .28) * 3.5
    return pack(.69 + .075 * tool + .045 * cloud + .13 * fleck,
                .44 - .035 * tool - .07 * fleck,
                .13 * math.cos(x) * math.cos(y), -.13 * math.sin(x) * math.sin(y))


def mail_tile(u, v, noise):
    # Staggered oval links. Alternating row lean and over/under depth break up crossings.
    x, y = 28 * u, 36 * v
    row_index = math.floor(y + .5)
    best = None
    for row in range(row_index - 1, row_index + 2):
        odd = row % 2
        dy = y - row
        lean = .16 if odd else -.16
        dx = (x - .5 * odd + lean * dy + .5) % 1.0 - .5
        ox, oy = dx / .45, dy / .83
        distance = math.hypot(ox, oy)
        wire = (distance - 1.0) / .31
        if abs(wire) >= 1.0:
            continue
        relief = math.sqrt(1 - wire * wire)
        depth = relief + (.21 if (dx >= 0) == bool(odd) else 0)
        if best is None or depth > best[0]:
            best = depth, wire, relief, ox, oy, distance
    if best is None:
        return pack(.16 + .10 * noise, .69, 0, 0)
    _, wire, relief, ox, oy, distance = best
    return pack(.37 + .47 * relief - .08 * oy + noise * .11,
                .48 - .06 * relief + .06 * noise,
                .53 * wire * ox / distance, .53 * wire * oy / distance)


def cloth_tile(u, v, noise):
    warp = 62 * u
    weft = 66 * v
    warp_top = (int(warp) + int(weft)) % 2 == 0
    across, along = (warp, weft) if warp_top else (weft, warp)
    ridge = math.sin(math.pi * (across % 1.0))
    ribs = math.cos(TAU * (3 * across + .15 * math.sin(TAU * along)))
    dye = math.sin(TAU * (3 * u + 5 * v)) * math.cos(TAU * (5 * u - 2 * v))
    slope = .22 * math.cos(math.pi * (across % 1.0))
    return pack(.56 + .23 * ridge + .025 * ribs + .055 * dye + .08 * noise,
                .87 + .03 * (1.0 - ridge) + .025 * noise,
                slope if warp_top else 0, slope if not warp_top else 0)


def steel_tile(u, v, noise):
    # Long parallel brushing with a weaker cross-pass and shallow scuffs.
    brush = TAU * (176 * u + v) + .66 * math.sin(TAU * (5 * u - 2 * v))
    scuff = math.sin(TAU * (43 * u - 3 * v)) * math.sin(TAU * (4 * u + 7 * v))
    line = math.cos(brush)
    return pack(.73 + .064 * line + .050 * scuff + .045 * noise,
                .35 + .045 * scuff + .035 * noise,
                .135 * math.sin(brush) + .060 * scuff, .033 * scuff)


def write_atlas(path):
    coordinates = [(index + .5) / TILE for index in range(TILE)]
    patterns = (gold_tile, mail_tile, cloth_tile, steel_tile)
    quadrants = []
    for pattern in patterns:
        rows = []
        for y, v in enumerate(coordinates):
            middle = b"".join(pattern(u, v, grain(x, y)) for x, u in enumerate(coordinates))
            rows.append(middle[-4 * PADDING:] + middle + middle[:4 * PADDING])
        quadrants.append(rows[-PADDING:] + rows + rows[:PADDING])

    # A standard 8-bit RGBA PNG keeps the baker independent of UE's Python packages.
    image = bytearray()
    for left, right in ((0, 1), (2, 3)):
        for row in range(QUADRANT):
            image.extend(b"\0" + quadrants[left][row] + quadrants[right][row])

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    header = struct.pack(">IIBBBBB", SIZE, SIZE, 8, 6, 0, 0, 0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
                     + chunk(b"IDAT", zlib.compress(image, 6)) + chunk(b"IEND", b""))


def save(assets, asset):
    if not assets.save_loaded_asset(asset, only_if_is_dirty=False):
        raise RuntimeError(f"Could not save {asset.get_path_name()}")


def prepare_atlas(unreal, assets, asset_tools):
    path = f"{MATERIALS}/{ATLAS_NAME}"
    texture = assets.load_asset(path) if assets.does_asset_exist(path) else None
    if texture and assets.get_metadata_tag(texture, "RegimentElfAtlasRevision") == ATLAS_REVISION:
        return texture

    with tempfile.TemporaryDirectory(prefix="regiment-elf-atlas-") as temp:
        source = Path(temp) / f"{ATLAS_NAME}.png"
        write_atlas(source)
        task = unreal.AssetImportTask()
        for key, value in {
            "filename": str(source), "destination_path": MATERIALS, "automated": True,
            "replace_existing": True, "save": False,
        }.items():
            task.set_editor_property(key, value)
        asset_tools.import_asset_tasks([task])
        texture = assets.load_asset(path)
        if not isinstance(texture, unreal.Texture2D):
            raise RuntimeError(f"Could not import {path}")
        for key, value in {
            "srgb": False, "compression_settings": unreal.TextureCompressionSettings.TC_BC7,
            "mip_gen_settings": unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE,
            "address_x": unreal.TextureAddress.TA_CLAMP, "address_y": unreal.TextureAddress.TA_CLAMP,
        }.items():
            texture.set_editor_property(key, value)
        if (texture.blueprint_get_size_x(), texture.blueprint_get_size_y()) != (SIZE, SIZE):
            raise RuntimeError(f"Unexpected atlas resolution at {path}")
        assets.set_metadata_tag(texture, "RegimentElfAtlasRevision", ATLAS_REVISION)
        save(assets, texture)
    return texture


def prepare_material(unreal, assets, asset_tools, texture):
    path = f"{MATERIALS}/{MATERIAL_NAME}"
    material = assets.load_asset(path) if assets.does_asset_exist(path) else None
    if material is None:
        material = asset_tools.create_asset(MATERIAL_NAME, MATERIALS, unreal.Material, unreal.MaterialFactoryNew())
    if not isinstance(material, unreal.Material):
        raise RuntimeError(f"Could not create {path}")

    editor = unreal.MaterialEditingLibrary
    props = unreal.MaterialProperty
    existing = editor.get_material_property_input_node(material, props.MP_BASE_COLOR)
    rebuild = (not isinstance(existing, unreal.MaterialExpressionCustom)
               or existing.get_editor_property("description") != GRAPH_REVISION)

    def expression(kind, x, y, **properties):
        node = editor.create_material_expression(material, kind, x, y)
        for key, value in properties.items():
            node.set_editor_property(key, value)
        return node

    if rebuild:
        editor.delete_all_material_expressions(material)
        sample = expression(unreal.MaterialExpressionTextureObject, -700, -180, texture=texture,
                            sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        uv = expression(unreal.MaterialExpressionTextureCoordinate, -700, 0, coordinate_index=0)
        profile = expression(unreal.MaterialExpressionTextureCoordinate, -700, 110, coordinate_index=1)
        tint = expression(unreal.MaterialExpressionVectorParameter, -700, 220, parameter_name="SurfaceTint",
                          default_value=unreal.LinearColor.WHITE)
        shader = expression(unreal.MaterialExpressionCustom, -400, 0, description=GRAPH_REVISION,
                            code=SURFACE_SHADER, output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3)
        inputs = [("Atlas", sample, ""), ("UV", uv, ""), ("Surface", profile, ""), ("Tint", tint, "RGB")]
        custom_inputs = []
        for name, _, _ in inputs:
            custom_input = unreal.CustomInput()
            custom_input.set_editor_property("input_name", name)
            custom_inputs.append(custom_input)
        shader.set_editor_property("inputs", custom_inputs)
        outputs = [("SurfaceRoughness", props.MP_ROUGHNESS, unreal.CustomMaterialOutputType.CMOT_FLOAT1),
                   ("SurfaceMetallic", props.MP_METALLIC, unreal.CustomMaterialOutputType.CMOT_FLOAT1),
                   ("SurfaceNormal", props.MP_NORMAL, unreal.CustomMaterialOutputType.CMOT_FLOAT3)]
        custom_outputs = []
        for name, _, kind in outputs:
            custom_output = unreal.CustomOutput()
            custom_output.set_editor_property("output_name", name)
            custom_output.set_editor_property("output_type", kind)
            custom_outputs.append(custom_output)
        shader.set_editor_property("additional_outputs", custom_outputs)
        for name, node, output in inputs:
            if not editor.connect_material_expressions(node, output, shader, name):
                raise RuntimeError(f"Could not connect shader input {name}")
        for name, prop, _ in [("", props.MP_BASE_COLOR, None)] + outputs:
            if not editor.connect_material_property(shader, name, prop):
                raise RuntimeError(f"Could not connect material property {prop}")

    usage = unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES
    enable_usage = not editor.has_material_usage(material, usage)
    if enable_usage:
        editor.set_base_material_usage(material, usage)
        if not editor.has_material_usage(material, usage):
            raise RuntimeError(f"Could not enable instancing on {path}")
    if rebuild or enable_usage:
        editor.recompile_material(material)
        save(assets, material)


def main():
    import unreal

    assets = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    texture = prepare_atlas(unreal, assets, tools)
    prepare_material(unreal, assets, tools, texture)
    unreal.log(f"Regiment Elven Houses surfaces ready in {MATERIALS}")


if __name__ == "__main__":
    main()
