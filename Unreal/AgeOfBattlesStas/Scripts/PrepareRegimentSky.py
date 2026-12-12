"""Generate the shared sky dome material using Unreal's built-in cloud mask."""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))

import unreal

from PrepareRegimentTerrainMaterials import ASSETS, EDITOR, TOOLS, connect, custom, expression, vector


DIRECTORY = "/Game/Battle/Materials/Terrain"
NAME = "M_RegimentSkyDome"
CLOUD_MASK = "/Engine/EngineSky/T_Sky_Clouds_M"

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
    // The mask tiles horizontally. Keep both samples inside its vertical edges.
    float Phase = 0.18 * (CloudLayout.w - 0.5);
    float2 Drift = Seconds * CloudWind.xy;
    float2 UV = Disk * float2(0.62, 0.32) + float2(CloudLayout.z, 0.52 + Phase) - Drift;
    float2 DetailUV = float2(Disk.x + Disk.y, Disk.y - Disk.x) * float2(0.94, 0.19)
                      + float2(CloudLayout.z + 0.43, 0.52 - Phase) - Drift * .72;
    UV.y = 1.0 - abs(frac(UV.y * .5) * 2.0 - 1.0);
    DetailUV.y = 1.0 - abs(frac(DetailUV.y * .5) * 2.0 - 1.0);
    float Body = Texture2DSample(CloudMask, CloudMaskSampler, UV).r;
    float Detail = Texture2DSample(CloudMask, CloudMaskSampler, DetailUV).r;
    float Field = Body * 0.78 + Detail * 0.22;
    float Amount = smoothstep(CloudLayout.x - 0.05, CloudLayout.x + 0.09, Field)
                   * smoothstep(0.008, 0.07, Height) * CloudLayout.y;
    float Edge = saturate(1.0 - (Field - CloudLayout.x) * 3.1);
    float3 Clouds = lerp(CloudShade, CloudLight, saturate(0.20 + Edge * 0.58 + Detail * 0.18));
    Clouds += SunGlow * (0.40 * Edge * pow(TowardSun, 12.0));
    Sky = lerp(Sky, Clouds, Amount);
}

return Sky;
"""


def prepare():
    path = f"{DIRECTORY}/{NAME}"
    if ASSETS.does_asset_exist(path):
        material = ASSETS.load_asset(path)
        node = EDITOR.get_material_property_input_node(material, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        if not isinstance(node, unreal.MaterialExpressionCustom):
            raise RuntimeError(f"Expected sky color expression in {path}")
        node.set_editor_property("code", SKY_COLOR)
        inputs = list(node.get_editor_property("inputs"))
        for name, source, output in (
            ("Seconds", lambda: expression(material, unreal.MaterialExpressionTime, -620, 1090, ignore_pause=True), ""),
            ("CloudWind", lambda: vector(material, "CloudWind", (.0021, .00073, 0.), 1210), "RGB"),
        ):
            if any(str(pin.get_editor_property("input_name")) == name for pin in inputs):
                continue
            pin = unreal.CustomInput()
            pin.set_editor_property("input_name", name)
            inputs.append(pin)
            node.set_editor_property("inputs", inputs)
            if not EDITOR.connect_material_expressions(source(), output, node, name):
                raise RuntimeError(f"Could not connect sky dome input {name}")
    else:
        material = TOOLS.create_asset(NAME, DIRECTORY, unreal.Material, unreal.MaterialFactoryNew())
        if not material:
            raise RuntimeError(f"Could not create {path}")
        material.set_editor_property("two_sided", True)
        material.set_editor_property("is_sky", True)
        material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
        clouds = unreal.load_asset(CLOUD_MASK)
        if not clouds:
            raise RuntimeError(f"Could not load {CLOUD_MASK}")
        mask = expression(material, unreal.MaterialExpressionTextureObject, -620, 80, texture=clouds,
                          sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_COLOR if clouds.srgb else
                          unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        layout = expression(material, unreal.MaterialExpressionVectorParameter, -620, 960,
                            parameter_name="CloudLayout", default_value=unreal.LinearColor(.46, .85, .4, .6))
        value = custom(material, SKY_COLOR, unreal.CustomMaterialOutputType.CMOT_FLOAT3, [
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
        ])
        connect(value, unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    errors = EDITOR.recompile_material(material)
    if errors:
        raise RuntimeError(f"Could not compile {path}: " + "\n".join(errors))
    if not ASSETS.save_loaded_asset(material):
        raise RuntimeError(f"Could not save {path}")
    unreal.log(f"Prepared battlefield sky material {path}")


if __name__ == "__main__":
    prepare()
