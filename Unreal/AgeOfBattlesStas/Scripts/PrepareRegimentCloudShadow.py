"""Generate the moving cloud shade shared by the battlefield daylight profiles."""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))

import unreal

from PrepareRegimentTerrainMaterials import ASSETS, EDITOR, TOOLS, connect, custom, expression, scalar


DIRECTORY = "/Game/Battle/Materials/Terrain"
NAME = "M_RegimentCloudShadow"
CLOUD_MASK = "/Engine/EngineSky/T_Sky_Clouds_M"

SHADE = """
// Mirror interior UVs so the sky texture's opposite borders never meet.
float2 P = float2(dot(World.xy, float2(0.978, 0.208)), dot(World.xy, float2(-0.208, 0.978)));
float2 UV = P / 46000.0 - Seconds * float2(0.0074, 0.0034);
float2 MirroredUV = abs(frac(UV * 0.5) * 2.0 - 1.0);
float Body = Texture2DSampleLevel(CloudMask, CloudMaskSampler, lerp(0.03, 0.97, MirroredUV), 2.0).r;
float Coverage = smoothstep(0.07, 0.42, Body);
return 1.0 - saturate(Strength) * Coverage;
"""


def prepare():
    path = f"{DIRECTORY}/{NAME}"
    output = unreal.MaterialProperty.MP_EMISSIVE_COLOR
    if ASSETS.does_asset_exist(path):
        material = ASSETS.load_asset(path)
        node = EDITOR.get_material_property_input_node(material, output)
        if not isinstance(node, unreal.MaterialExpressionCustom):
            raise RuntimeError(f"Expected a cloud shade expression in {path}")
        inputs = list(node.get_editor_property("inputs"))
        if not any(str(pin.get_editor_property("input_name")) == "Strength" for pin in inputs):
            strength_pin = unreal.CustomInput()
            strength_pin.set_editor_property("input_name", "Strength")
            node.set_editor_property("inputs", inputs + [strength_pin])
            strength = scalar(material, "CloudShadowStrength", .28, 380)
            if not EDITOR.connect_material_expressions(strength, "", node, "Strength"):
                raise RuntimeError(f"Could not connect cloud shadow strength in {path}")
        node.set_editor_property("code", SHADE)
    else:
        material = TOOLS.create_asset(NAME, DIRECTORY, unreal.Material, unreal.MaterialFactoryNew())
        if not material:
            raise RuntimeError(f"Could not create {path}")
        material.set_editor_property("material_domain", unreal.MaterialDomain.MD_LIGHT_FUNCTION)
        clouds = unreal.load_asset(CLOUD_MASK)
        if not clouds:
            raise RuntimeError(f"Could not load {CLOUD_MASK}")
        mask = expression(material, unreal.MaterialExpressionTextureObject, -620, 100, texture=clouds,
                          sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_COLOR if clouds.srgb else
                          unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        node = custom(material, SHADE, unreal.CustomMaterialOutputType.CMOT_FLOAT1, [
            ("World", expression(material, unreal.MaterialExpressionWorldPosition, -620, 0), "XYZ"),
            ("CloudMask", mask, ""),
            ("Seconds", expression(material, unreal.MaterialExpressionTime, -620, 250, ignore_pause=True), ""),
            ("Strength", scalar(material, "CloudShadowStrength", .28, 380), ""),
        ])
        connect(node, output)

    EDITOR.recompile_material(material)
    if not ASSETS.save_loaded_asset(material):
        raise RuntimeError(f"Could not save {path}")
    unreal.log(f"Prepared battlefield cloud shadow material {path}")


if __name__ == "__main__":
    prepare()
