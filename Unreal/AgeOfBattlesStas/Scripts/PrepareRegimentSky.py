"""Generate the shared sky dome material."""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))

import unreal

from PrepareRegimentTerrainMaterials import ASSETS, EDITOR, TOOLS, connect, custom, expression, vector
from RegimentCloudDensity import prepare_texture


DIRECTORY = "/Game/Battle/Materials/Terrain"
NAME = "M_RegimentSkyDome"

SKY_COLOR = """
float3 Ray = normalize(-ViewDirection);
float Height = saturate(Ray.z);
float Vertical = pow(Height, 0.58);
float3 Sky = lerp(Horizon, Zenith, Vertical);
float TowardSun = saturate(dot(Ray, normalize(SunDirection)));
float Glow = pow(TowardSun, 9.0) * (0.9 - 0.48 * Vertical) + 0.44 * pow(TowardSun, 84.0);
Sky += SunGlow * Glow;
Sky += SunGlow * (2.3 * smoothstep(0.99975, 0.99994, TowardSun));

if (Ray.z > 0.0)
{
    // Stereographic projection maps the upper hemisphere to a disk without an azimuth seam.
    float2 Disk = Ray.xy / (1.0 + Height);
    float2 MovingDisk = Disk * .96 - Seconds * CloudWind.xy;
    float2 UV = MovingDisk + CloudLayout.zw;
    // Sample smaller billows at a rotated angle with the same apparent wind.
    float2 DetailUV = float2(MovingDisk.x + MovingDisk.y, MovingDisk.y - MovingDisk.x) * 1.52
                      + CloudLayout.zw + float2(.43, .27);
    float Body = Texture2DSample(CloudMask, CloudMaskSampler, UV).r;
    float Detail = Texture2DSample(CloudMask, CloudMaskSampler, DetailUV).r;
    float Field = Body * .88 + Detail * .12;
    // Remap the existing weather profiles to this mask's density range.
    float Threshold = .385 + (CloudLayout.x - .26) * .37;
    float Amount = smoothstep(Threshold - .05, Threshold + .09, Field)
                   * smoothstep(0.008, 0.07, Height) * CloudLayout.y;
    float Edge = saturate(1.0 - (Field - Threshold) * 3.1);
    float3 Clouds = lerp(CloudShade, CloudLight, saturate(0.20 + Edge * 0.58 + Detail * 0.18));
    Clouds += SunGlow * (0.40 * Edge * pow(TowardSun, 12.0));
    Sky = lerp(Sky, Clouds, Amount);
}

return Sky;
"""


def prepare():
    clouds = prepare_texture()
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
                        parameter_name="CloudLayout", default_value=unreal.LinearColor(.46, .85, .4, .6))
    inputs = [
        ("ViewDirection", expression(material, unreal.MaterialExpressionCameraVectorWS, -620, 0), ""),
        ("CloudMask", mask, ""),
        ("Zenith", vector(material, "Zenith", (.09, .27, .57), 165), "RGB"),
        ("Horizon", vector(material, "Horizon", (.53, .69, .79), 260), "RGB"),
        ("CloudShade", vector(material, "CloudShade", (.36, .43, .54), 380), "RGB"),
        ("CloudLight", vector(material, "CloudLight", (.87, .93, 1.00), 500), "RGB"),
        ("SunDirection", vector(material, "SunDirection", (-.55, .37, .75), 620), "RGB"),
        ("SunGlow", vector(material, "SunGlow", (.47, .30, .10), 740), "RGB"),
        ("CloudLayout", layout, "RGBA"),
        ("Seconds", expression(material, unreal.MaterialExpressionTime, -620, 1090, ignore_pause=True), ""),
        ("CloudWind", vector(material, "CloudWind", (.0021, .00073, 0.), 1210), "RGB"),
    ]
    value = custom(material, SKY_COLOR, unreal.CustomMaterialOutputType.CMOT_FLOAT3, inputs)
    connect(value, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    connected = list(EDITOR.get_inputs_for_material_expression(material, value))
    if connected != [source for _, source, _ in inputs]:
        raise RuntimeError(f"Unconnected input on the sky dome expression in {path}")

    errors = EDITOR.recompile_material(material)
    if errors:
        raise RuntimeError(f"Could not compile {path}: " + "\n".join(errors))
    if not ASSETS.save_loaded_asset(material):
        raise RuntimeError(f"Could not save {path}")
    unreal.log(f"Prepared battlefield sky material {path}")


if __name__ == "__main__":
    prepare()
