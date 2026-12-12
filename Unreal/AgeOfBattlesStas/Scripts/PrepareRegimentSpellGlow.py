"""Generate the cooked emissive surface used by the instanced spell effects."""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))

import unreal

from PrepareRegimentTerrainMaterials import ASSETS, EDITOR, TOOLS, compile_material, connect, vector


DIRECTORY = "/Game/Battle/Materials"
NAME = "M_RegimentSpellGlow"


def prepare():
    path = f"{DIRECTORY}/{NAME}"
    if ASSETS.does_asset_exist(path):
        material = ASSETS.load_asset(path)
        EDITOR.delete_all_material_expressions(material)
    else:
        material = TOOLS.create_asset(NAME, DIRECTORY, unreal.Material, unreal.MaterialFactoryNew())
    if not material:
        raise RuntimeError(f"Could not create or load {path}")
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    color = vector(material, "Color", (1.0, 1.0, 1.0), 0)
    emissive = unreal.MaterialProperty.MP_EMISSIVE_COLOR
    connect(color, emissive)
    usage = unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES
    EDITOR.set_base_material_usage(material, usage)
    if EDITOR.get_material_property_input_node(material, emissive) != color or not EDITOR.has_material_usage(material, usage):
        raise RuntimeError(f"Missing emissive color or instancing on {path}")
    compile_material(material)
    if not ASSETS.save_loaded_asset(material):
        raise RuntimeError(f"Could not save {path}")
    unreal.log(f"Prepared spell glow material {path}")


if __name__ == "__main__":
    prepare()
