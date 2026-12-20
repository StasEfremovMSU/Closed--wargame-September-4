"""Build the Golden Lion storm sky via UnrealEditor-Cmd -run=pythonscript -script=<this file>."""

from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from PrepareRegimentTerrainMaterials import (
    ASSETS, DIRECTORY, EDITOR, TOOLS, compile_material, connect, custom, expression, vector,
)


NAME = "M_RegimentMireSky"
CLOUD_DENSITY = "T_RegimentCloudDensity"

STORM_SKY = """
float3 Ray = normalize(-ViewDirection);
float3 Sun = normalize(SunDirection);
float3 TowardSun = normalize(float3(Sun.xy, 0.0));
float3 AcrossSun = float3(-TowardSun.y, TowardSun.x, 0.0);
float Elevation = Ray.z;
float H = max(0.0, Elevation);
float Facing = smoothstep(.08, .73, dot(Ray, TowardSun));
float Azimuth = dot(Ray, AcrossSun);

// Keep the band of trailing clouds visible from a downward tactical camera.
float2 Disk = Ray.xy / (1.0 + 1.6 * H);
float2 Drift = Disk * .97 - Seconds * CloudWind.xy;
float2 UV = Drift + CloudLayout.zw;
float2 BillowUV = float2(Drift.x + Drift.y, Drift.y - Drift.x) * 1.86
                  + CloudLayout.zw + float2(.42, .27);
float Body = Texture2DSample(CloudMask, CloudMaskSampler, UV).r;
float Billows = Texture2DSample(CloudMask, CloudMaskSampler, BillowUV).r;
float Curls = Texture2DSample(CloudMask, CloudMaskSampler, BillowUV * 2.04 + .36).r;
float Density = dot(float3(Body, Billows, Curls), float3(.66, .25, .09));
float Threshold = .215 + .25 * (CloudLayout.x - .235);

// The opening is the low, ragged lip of the cloud shelf below the actual sun.
float OpeningHeight = .52 * Sun.z;
float2 Opening = float2(Azimuth / .32, (Elevation - OpeningHeight) / .096);
float GapRoll = sqrt(dot(Opening, Opening)) + .72 * (Billows - .45) + .36 * (Curls - .45);
float Gap = Facing * (1.0 - smoothstep(.30, 1.12, GapRoll));
float Cover = smoothstep(Threshold - .08, Threshold + .115, Density - Gap * .30)
              * smoothstep(-.015, .034, Elevation) * CloudLayout.y;

float SunFalloff = Facing * exp2(-17.0 * Azimuth * Azimuth - 18.0 * abs(Elevation - OpeningHeight));
float3 Sky = lerp(Horizon * .64, Zenith, smoothstep(-.008, .29, Elevation));
Sky += SunGlow * (.16 * SunFalloff + .84 * Gap * Gap);
float ShadeField = smoothstep(.23, .79, .58 * Body + .42 * Billows);
float Rim = (1.0 - smoothstep(.24, .69, Density - .16 * Gap)) * (0.25 + .75 * SunFalloff);
float3 Cloud = lerp(CloudShade, CloudLight, .09 + .24 * ShadeField + .55 * Rim);
Cloud *= .72 + .35 * Billows + .23 * Curls;
Cloud += SunGlow * (.12 * Rim * Gap + .21 * Rim * Rim * SunFalloff);
Sky = lerp(Sky, Cloud, saturate(Cover));

// Fan light through gaps in the cloud lip. Wind shifts the openings and the beams together.
float Down = OpeningHeight - Elevation;
float Fan = (Azimuth - .012 * (Body - .45)) / max(.035, Down + .045);
float Sway = .10 * sin(Seconds * .070) + .10 * (Billows - .45);
float Beam = .65 * exp2(-145.0 * pow(abs(Fan + .70 + Sway), 2.0));
Beam += exp2(-95.0 * pow(abs(Fan - .02 + Sway), 2.0));
Beam += .49 * exp2(-175.0 * pow(abs(Fan - .72 + Sway), 2.0));
float Air = Facing * smoothstep(-.015, .031, Elevation) * smoothstep(-.026, .035, Down);
Sky += SunGlow * (.43 * Beam * Air * (.43 + .57 * SunFalloff));

float Mist = exp2(-55.0 * H);
return lerp(Sky, Horizon * (.56 + .12 * SunFalloff), .69 * Mist);
"""


def prepare():
    unreal.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous([DIRECTORY], False)
    clouds = ASSETS.load_asset(f"{DIRECTORY}/{CLOUD_DENSITY}")
    if not clouds:
        raise RuntimeError(f"Missing the shared {CLOUD_DENSITY} texture")

    path = f"{DIRECTORY}/{NAME}"
    if ASSETS.does_asset_exist(path):
        material = ASSETS.load_asset(path)
        EDITOR.delete_all_material_expressions(material)
    else:
        material = TOOLS.create_asset(NAME, DIRECTORY, unreal.Material, unreal.MaterialFactoryNew())
    if not material:
        raise RuntimeError(f"Could not create or load {path}")
    material.set_editor_property("two_sided", True)
    material.set_editor_property("is_sky", True)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)

    mask = expression(material, unreal.MaterialExpressionTextureObject, -620, 80, texture=clouds,
                      sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_GRAYSCALE)
    layout = expression(material, unreal.MaterialExpressionVectorParameter, -620, 960,
                        parameter_name="CloudLayout", default_value=unreal.LinearColor(.235, .99, .30, .59))
    inputs = [
        ("ViewDirection", expression(material, unreal.MaterialExpressionCameraVectorWS, -620, 0), ""),
        ("CloudMask", mask, ""),
        ("Zenith", vector(material, "Zenith", (.076, .035, .038), 165), "RGB"),
        ("Horizon", vector(material, "Horizon", (.34, .145, .069), 260), "RGB"),
        ("CloudShade", vector(material, "CloudShade", (.027, .016, .018), 380), "RGB"),
        ("CloudLight", vector(material, "CloudLight", (.31, .133, .067), 500), "RGB"),
        ("SunDirection", vector(material, "SunDirection", (.584, -.775, .242), 620), "RGB"),
        ("SunGlow", vector(material, "SunGlow", (.80, .34, .085), 740), "RGB"),
        ("CloudLayout", layout, "RGBA"),
        ("Seconds", expression(material, unreal.MaterialExpressionTime, -620, 1090, ignore_pause=True), ""),
        ("CloudWind", vector(material, "CloudWind", (.0021, .00073, 0.), 1210), "RGB"),
    ]
    value = custom(material, STORM_SKY, unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs)
    connect(value, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    if list(EDITOR.get_inputs_for_material_expression(material, value)) != [source for _, source, _ in inputs]:
        raise RuntimeError(f"Unconnected input on the sky dome expression in {path}")
    compile_material(material)
    if not ASSETS.save_loaded_asset(material):
        raise RuntimeError(f"Could not save {path}")
    unreal.log(f"Prepared Golden Lion storm sky {path}")


if __name__ == "__main__":
    prepare()
