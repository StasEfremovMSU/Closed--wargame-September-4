"""Generate the moving cloud shade shared by the battlefield daylight profiles."""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))

import unreal

from PrepareRegimentTerrainMaterials import ASSETS, EDITOR, TOOLS, connect, custom, expression, scalar
from RegimentCloudDensity import prepare_texture


DIRECTORY = "/Game/Battle/Materials/Terrain"
NAME = "M_RegimentCloudShadow"

SHADE = """
// A 1.4 km repeat gives broad patches at the sky's prevailing wind (3.1 m/s).
float2 UV = World.xy / 140000.0 - Seconds * float2(.0021, .00073);
float Body = Texture2DSampleLevel(CloudMask, CloudMaskSampler, UV, 2.0).r;
float Coverage = smoothstep(.44, .62, Body);
return 1.0 - saturate(Strength) * Coverage;
"""


def prepare():
    clouds = prepare_texture()
    path = f"{DIRECTORY}/{NAME}"
    output = unreal.MaterialProperty.MP_EMISSIVE_COLOR
    if ASSETS.does_asset_exist(path):
        material = ASSETS.load_asset(path)
        node = EDITOR.get_material_property_input_node(material, output)
        if not isinstance(node, unreal.MaterialExpressionCustom):
            raise RuntimeError(f"Expected a cloud shade expression in {path}")
        inputs = list(node.get_editor_property("inputs"))
        pin_names = [str(pin.get_editor_property("input_name")) for pin in inputs]
        connections = list(EDITOR.get_inputs_for_material_expression(material, node))
        mask = connections[pin_names.index("CloudMask")]
        if not isinstance(mask, unreal.MaterialExpressionTextureObject):
            raise RuntimeError(f"Expected a connected cloud texture in {path}")
        mask.set_editor_property("texture", clouds)
        mask.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_GRAYSCALE)
        if "Strength" not in pin_names:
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
        mask = expression(material, unreal.MaterialExpressionTextureObject, -620, 100, texture=clouds,
                          sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_GRAYSCALE)
        node = custom(material, SHADE, unreal.CustomMaterialOutputType.CMOT_FLOAT1, [
            ("World", expression(material, unreal.MaterialExpressionWorldPosition, -620, 0), "XYZ"),
            ("CloudMask", mask, ""),
            ("Seconds", expression(material, unreal.MaterialExpressionTime, -620, 250, ignore_pause=True), ""),
            ("Strength", scalar(material, "CloudShadowStrength", .28, 380), ""),
        ])
        connect(node, output)

    errors = EDITOR.recompile_material(material)
    if errors:
        raise RuntimeError(f"Could not compile {path}: " + "\n".join(errors))
    if not ASSETS.save_loaded_asset(material):
        raise RuntimeError(f"Could not save {path}")
    unreal.log(f"Prepared battlefield cloud shadow material {path}")


if __name__ == "__main__":
    prepare()
