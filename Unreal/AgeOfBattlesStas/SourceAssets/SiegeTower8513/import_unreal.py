"""Import the split SiegeTower8513 FBXs and their common material into BattleScenery."""
from pathlib import Path
import sys

import unreal as ue

base = Path(__file__).resolve().parent
folder = '/BattleScenery/Meshes/SiegeTower8513'
assets = ue.get_editor_subsystem(ue.EditorAssetSubsystem)
tools = ue.AssetToolsHelpers.get_asset_tools()
materials = ue.MaterialEditingLibrary
assets.make_directory(folder)
ue.SystemLibrary.execute_console_command(None, 'Interchange.FeatureFlags.Import.FBX 0')
ue.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous([folder], True)


def import_asset(file, fbx=None):
    task = ue.AssetImportTask()
    task.filename = str(file)
    task.destination_path = folder
    task.automated = True
    task.replace_existing = True
    task.save = True
    if fbx:
        task.options = fbx
        task.factory = ue.FbxFactory()
    tools.import_asset_tasks([task])
    asset = ue.load_asset(folder + '/' + file.stem)
    assert asset, task.imported_object_paths
    return asset


body_only = '--body-only' in sys.argv[1:]
material_name = 'M_SiegeTower8513'
material_path = folder + '/' + material_name
material = ue.load_asset(material_path) if assets.does_asset_exist(material_path) else None
if body_only:
    assert material
else:
    material = material or tools.create_asset(material_name, folder, ue.Material, ue.MaterialFactoryNew())
    materials.delete_all_material_expressions(material)
    material.set_editor_property('two_sided', True)
    for i, (name, sampler, outputs) in enumerate([
        ('Color', ue.MaterialSamplerType.SAMPLERTYPE_COLOR, [('RGB', 'BASE_COLOR')]),
        ('Normal', ue.MaterialSamplerType.SAMPLERTYPE_NORMAL, [('RGB', 'NORMAL')]),
        ('ORM', ue.MaterialSamplerType.SAMPLERTYPE_MASKS, [('R', 'AMBIENT_OCCLUSION'), ('G', 'ROUGHNESS'), ('B', 'METALLIC')]),
    ]):
        image = import_asset(base / 'Textures' / ('T_SiegeTower8513_' + name + '.png'))
        if name != 'Color':
            image.set_editor_property('srgb', False)
            image.set_editor_property('compression_settings', ue.TextureCompressionSettings.TC_NORMALMAP if name == 'Normal' else ue.TextureCompressionSettings.TC_MASKS)
            image.set_editor_property('flip_green_channel', name == 'Normal')
            assets.save_loaded_asset(image, False)
        node = materials.create_material_expression(material, ue.MaterialExpressionTextureSample, -350, i * 250)
        node.texture = image
        node.sampler_type = sampler
        for pin, prop in outputs:
            assert materials.connect_material_property(node, pin, getattr(ue.MaterialProperty, 'MP_' + prop))
    materials.set_base_material_usage(material, ue.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    materials.recompile_material(material)
    assert assets.save_loaded_asset(material, False)

options = ue.FbxImportUI()
options.automated_import_should_detect_type = False
options.mesh_type_to_import = ue.FBXImportType.FBXIT_STATIC_MESH
options.import_materials = False
options.import_textures = False
options.static_mesh_import_data.auto_generate_collision = False
mesh_names = ['FortSiegeTower8513Body']
if not body_only:
    mesh_names.append('FortSiegeTower8513Bridge')
for name in mesh_names:
    mesh = import_asset(base / 'Models' / (name + '.fbx'), options)
    mesh.set_material(0, material)
    assert assets.save_loaded_asset(mesh, False)
    ue.log(f'DAYKAN_SIEGE_MESH {name} {mesh.get_bounds()}')
