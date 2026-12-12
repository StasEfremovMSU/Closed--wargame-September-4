"""Export the ready SiegeTower8513 mesh and its drawbridge with separate pivots."""
from pathlib import Path
import sys

import bmesh
import bpy
from mathutils import Vector

base = Path(__file__).resolve().parent
bpy.ops.wm.open_mainfile(filepath=str(base / 'FortSiegeTower8513.blend'))
original = bpy.data.objects['FortSiegeTower8513']
# The supplied mesh's bridge boards, stringers, edges and rivets are one
# contiguous vertex range. Every polygon belongs wholly to one side of it.
bridge_vertices = range(736, 1152)
# The two front strands are each a separate six-sided tube. Keep the two
# rear stays attached to the body, and let the runtime draw the front strands.
moving_rope_vertices = {*range(3848, 3860), *range(4280, 4292)}
assert len(original.data.vertices) == 8452
for polygon in original.data.polygons:
    assert len({index in bridge_vertices for index in polygon.vertices}) == 1
    assert len({index in moving_rope_vertices for index in polygon.vertices}) == 1

for name, is_bridge in [('FortSiegeTower8513Body', False), ('FortSiegeTower8513Bridge', True)]:
    if is_bridge and '--body-only' in sys.argv:
        continue
    obj = original.copy()
    obj.data = original.data.copy()
    obj.name = name
    bpy.context.collection.objects.link(obj)
    mesh = bmesh.new()
    mesh.from_mesh(obj.data)
    bmesh.ops.delete(mesh, geom=[v for v in mesh.verts if (v.index in bridge_vertices) != is_bridge
                               or v.index in moving_rope_vertices], context='VERTS')
    if is_bridge:
        bmesh.ops.translate(mesh, verts=list(mesh.verts), vec=Vector((0, 2.04, -4.8)))
    mesh.to_mesh(obj.data)
    mesh.free()
    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    obj.modifiers.new('Export triangulation', 'TRIANGULATE')
    bpy.ops.export_scene.fbx(filepath=str(base / 'Models' / (name + '.fbx')), use_selection=True,
                             apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS',
                             axis_forward='-Y', axis_up='Z', object_types={'MESH'},
                             use_tspace=True, path_mode='RELATIVE', embed_textures=False)
