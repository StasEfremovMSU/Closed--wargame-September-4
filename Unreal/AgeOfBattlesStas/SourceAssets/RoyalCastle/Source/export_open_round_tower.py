"""Export the tactical round tower without its canopy from the authored FBX."""
from pathlib import Path

import bmesh
import bpy


models = Path(__file__).resolve().parents[1] / 'Models'
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.fbx(filepath=str(models / 'TowerRoundHigh.fbx'))
tower, = (obj for obj in bpy.context.selected_objects if obj.type == 'MESH')
canopy = {'Cedar', 'Iron', 'Slate'}
roof_slots = {index for index, material in enumerate(tower.data.materials) if material.name in canopy}
assert len(roof_slots) == len(canopy)

mesh = bmesh.new()
mesh.from_mesh(tower.data)
overhead = [face for face in mesh.faces if face.material_index in roof_slots]
assert overhead and all((tower.matrix_world @ vertex.co).z >= 11.769 for face in overhead for vertex in face.verts)
bmesh.ops.delete(mesh, geom=overhead, context='FACES')
mesh.to_mesh(tower.data)
mesh.free()
for index in sorted(roof_slots, reverse=True):
    tower.data.materials.pop(index=index)
tower.name = 'TowerRoundHighOpen'
bpy.context.scene.unit_settings.system = 'METRIC'
bpy.context.scene.unit_settings.scale_length = .01
tower.scale *= 100
bpy.ops.export_scene.fbx(filepath=str(models / 'TowerRoundHighOpen.fbx'), use_selection=True,
                         axis_forward='-Y', axis_up='Z', apply_unit_scale=True,
                         apply_scale_options='FBX_SCALE_UNITS', mesh_smooth_type='FACE',
                         bake_anim=False, path_mode='STRIP')
