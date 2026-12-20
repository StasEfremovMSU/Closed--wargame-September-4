"""Build Golden Lion's masonry in UnrealEditor-Cmd -run=pythonscript -script=<this file>."""

from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from PrepareRegimentTerrainMaterials import (
    ASSETS, DIRECTORY, EDITOR, TOOLS, connect, custom, expression, prepare, scalar, vector,
)


MATERIAL = "M_RegimentMireStone"
TEXTURES = "/BattleScenery/Meshes/AntiqueFortress/Textures"
CHANNELS = (
    ("StoneAlbedo", "Color", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR),
    ("StoneNormal", "Normal", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL),
    ("StoneORM", "ORM", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS),
)

WEATHERED_STONE = """
struct FWeathering
{
    float Noise(float2 P)
    {
        float2 Cell = floor(P);
        float2 F = frac(P);
        F = F * F * (3.0 - 2.0 * F);
        float4 X = Cell.x + float4(0, 1, 0, 1);
        float4 Y = Cell.y + float4(0, 0, 1, 1);
        float4 T = frac(X * .1031 + Y * .11369);
        T *= T + 19.19;
        float4 V = frac(T * (T + 4.77));
        return lerp(lerp(V.x, V.y, F.x), lerp(V.z, V.w, F.x), F.y);
    }

    float Filtered(float2 P)
    {
        float Footprint = max(length(ddx(P)), length(ddy(P)));
        return lerp(Noise(P), .5, smoothstep(.22, 1.05, Footprint));
    }
};

FWeathering Weathering;
float3 P = World - Origin;
// Rock faces sample contiguous weathering around the corners of each module.
float2 Face = float2(dot(P.xy, float2(.81, .59)), P.z + dot(P.xy, float2(-.37, .49)));
float Mineral = Weathering.Filtered(Face * .008);
float Chips = Weathering.Filtered(Face * .046 + 53.0);
float Runoff = Weathering.Filtered(Face * float2(.035, .0036) + 71.0);
float Luma = dot(Albedo, float3(.2126, .7152, .0722));
float3 Grey = pow(max(.001, Luma), 1.12) * Tone * float3(1.03, 1.02, .99);
Grey *= .76 + .31 * Mineral + .33 * Chips;
Grey *= lerp(.69, 1.04, smoothstep(.17, .58, Runoff));

float MossBank = Weathering.Filtered(P.xy * .005 + 37.0);
// Groundwater stains exposed foundations, with denser growth sheltered by the joints.
float Reach = 83.0 + 175.0 * MossBank + 59.0 * (Chips - .5);
float Wet = 1.0 - smoothstep(-90.0, Reach + 45.0, P.z);
float Moss = Wet * smoothstep(.26, .77, .70 * Mineral + .30 * Chips);
float Joint = 1.0 - smoothstep(.11, .33, Luma);
Moss = saturate(Moss * (1.0 + .48 * Joint));
float3 MossColor = lerp(float3(.038, .046, .022), float3(.110, .118, .045), Chips);
Grey *= 1.0 - .29 * Wet;
Grey = lerp(Grey, MossColor * (.58 + .42 * saturate(Luma * 3.0)), .88 * Moss);

return float4(Grey, clamp(lerp(Roughness, .66, Wet) + .11 * Moss, .49, .99));
"""


def surface_texture(kind, channel):
    texture = ASSETS.load_asset(f"{TEXTURES}/T_{kind}_{channel}")
    if not texture:
        raise RuntimeError(f"Missing {kind} {channel} texture")
    return texture


def build(material):
    textures = {}
    for index, (parameter, channel, sampler) in enumerate(CHANNELS):
        textures[channel] = expression(
            material, unreal.MaterialExpressionTextureSampleParameter2D, -1020, 240 * index,
            parameter_name=parameter, texture=surface_texture("Ashlar", channel), sampler_type=sampler,
        )

    layer = custom(material, WEATHERED_STONE, unreal.CustomMaterialOutputType.CMOT_FLOAT4, [
        ("World", expression(material, unreal.MaterialExpressionWorldPosition, -620, 340), "XYZ"),
        ("Origin", vector(material, "BoardOrigin", (0., 0., 0.), 480), "RGB"),
        ("Tone", scalar(material, "StoneTone", .58, 620), ""),
        ("Albedo", textures["Color"], "RGB"),
        ("Roughness", textures["ORM"], "G"),
    ])
    rgb = expression(material, unreal.MaterialExpressionComponentMask, 30, -30, r=True, g=True, b=True, a=False)
    alpha = expression(material, unreal.MaterialExpressionComponentMask, 30, 120, r=False, g=False, b=False, a=True)
    for mask, prop in ((rgb, unreal.MaterialProperty.MP_BASE_COLOR), (alpha, unreal.MaterialProperty.MP_ROUGHNESS)):
        if not EDITOR.connect_material_expressions(layer, "", mask, ""):
            raise RuntimeError(f"Could not split stone material output for {prop}")
        connect(mask, prop)

    inputs = (
        (textures["Normal"], "RGB", unreal.MaterialProperty.MP_NORMAL),
        (textures["ORM"], "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION),
    )
    for source, pin, prop in inputs:
        if not EDITOR.connect_material_property(source, pin, prop):
            raise RuntimeError(f"Could not connect masonry texture to {prop}")

    connect(scalar(material, "StoneSpecular", .26, 760), unreal.MaterialProperty.MP_SPECULAR)
    usage = unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH
    EDITOR.set_base_material_usage(material, usage)
    if not EDITOR.has_material_usage(material, usage):
        raise RuntimeError("Could not enable mire material on animated gatehouses")


def variant(parent, kind, tone):
    name = f"MI_RegimentMire{kind}"
    path = f"{DIRECTORY}/{name}"
    instance = ASSETS.load_asset(path) if ASSETS.does_asset_exist(path) else TOOLS.create_asset(
        name, DIRECTORY, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew(),
    )
    if not instance:
        raise RuntimeError(f"Could not create {path}")

    EDITOR.set_material_instance_parent(instance, parent)
    for parameter, channel, _ in CHANNELS:
        texture = surface_texture(kind, channel)
        EDITOR.set_material_instance_texture_parameter_value(instance, parameter, texture)
        if EDITOR.get_material_instance_texture_parameter_value(instance, parameter) != texture:
            raise RuntimeError(f"Could not set {parameter} on {path}")
    EDITOR.set_material_instance_scalar_parameter_value(instance, "StoneTone", tone)
    if abs(EDITOR.get_material_instance_scalar_parameter_value(instance, "StoneTone") - tone) > .0001:
        raise RuntimeError(f"Could not set stone tone on {path}")
    if not ASSETS.save_loaded_asset(instance):
        raise RuntimeError(f"Could not save {path}")
    unreal.log(f"Prepared Golden Lion masonry variant {path}")


if __name__ == "__main__":
    unreal.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous([TEXTURES], False)
    prepare(MATERIAL, build, rebuild=True)
    parent = ASSETS.load_asset(f"{DIRECTORY}/{MATERIAL}")
    variant(parent, "Limestone", .66)
    variant(parent, "Paving", .52)
