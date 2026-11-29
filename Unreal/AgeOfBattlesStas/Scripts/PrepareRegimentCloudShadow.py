"""Generate the moving cloud shade projected by the sun over Wachau."""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))

import unreal

from PrepareRegimentTerrainMaterials import ASSETS, EDITOR, TOOLS, connect, custom, expression


DIRECTORY = "/Game/Battle/Materials/Terrain"
NAME = "M_RegimentCloudShadow"
CLOUD_MASK = "/Engine/EngineSky/T_Sky_Clouds_M"

SHADE = """
// World-space UVs keep the cloud shadow in place as the camera moves.
float2 UV = World.xy / 46000.0 - Seconds * float2(0.0074, 0.0034);
float Body = Texture2DSampleLevel(CloudMask, CloudMaskSampler, UV, 2.0).r;
float Coverage = smoothstep(0.07, 0.42, Body);
return 1.0 - 0.13 * Coverage;
"""


def prepare():
    path = f"{DIRECTORY}/{NAME}"
    output = unreal.MaterialProperty.MP_EMISSIVE_COLOR
    if ASSETS.does_asset_exist(path):
        material = ASSETS.load_asset(path)
        node = EDITOR.get_material_property_input_node(material, output)
        if not isinstance(node, unreal.MaterialExpressionCustom):
            raise RuntimeError(f"Expected a cloud shade expression in {path}")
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
        ])
        connect(node, output)

    EDITOR.recompile_material(material)
    if not ASSETS.save_loaded_asset(material):
        raise RuntimeError(f"Could not save {path}")
    unreal.log(f"Prepared battlefield cloud shadow material {path}")


if __name__ == "__main__":
    prepare()
