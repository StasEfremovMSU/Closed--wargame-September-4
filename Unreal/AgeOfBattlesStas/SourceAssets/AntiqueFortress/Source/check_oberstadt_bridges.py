"""Check the saved fortress library with Blender. Mesh coordinates are centimetres."""
import sys
from pathlib import Path

import bpy
from mathutils.bvhtree import BVHTree

sys.path.insert(0, str(Path(__file__).resolve().parent))
from court_layout import fit_towers


def vertices(obj):
    return [v.co.copy() for v in obj.data.vertices]


def surface(obj, coords=None, faces=None):
    if coords is None:
        coords = vertices(obj)
    if faces is None:
        faces = [p.vertices[:] for p in obj.data.polygons]
    return BVHTree.FromPolygons(coords, faces)


def near(expected, actual, tolerance=0.1):
    assert actual is not None and abs(expected - actual) < tolerance, (expected, actual)


def extent(obj, axis):
    coords = [v[axis] for v in vertices(obj)]
    return min(coords), max(coords)


def top(tree, x, y, start=900):
    point = tree.ray_cast((x, y, start), (0, 0, -1), start + 450)[0]
    return point.z if point is not None else None


def assembled(obj, y, z):
    # Unreal yaw +90 approaches +Y, which faces -Y in the authoring gate rig.
    return surface(obj, [(v.y, -v.x-y, v.z+z) for v in vertices(obj)])


def check_timber_route(span, bank, trestle):
    for obj, left, right in ((span, -250, 250), (bank, -125, 125)):
        near(left, extent(obj, 0)[0])
        near(right, extent(obj, 0)[1])
        tree = surface(obj)
        # Seams between individual boards leave a few narrow interruptions.
        for y in (-135, -88, 0, 88, 135):
            heights = [top(tree, x, y) for x in range(left+4, right-3, 5)]
            expected = [0 if obj == span else -.128*(x+125)
                        for x in range(left+4, right-3, 5)]
            covered = [z is not None and abs(z-wanted) < 1
                       for z, wanted in zip(heights, expected)]
            assert sum(covered) / len(covered) >= .78, (obj.name, y, heights)
        # Both end cuts have a level lane at the correct grade and are clear of rails.
        for x, z in ((left+3, 0), (right-3, 0 if obj == span else -32)):
            for y in (-135, 0, 135):
                near(z, top(tree, x, y), .6)
        for x in range(left+55, right-30, 17):
            assert tree.ray_cast((x, 0, 10), (0, 1, 0), 138)[0] is None
    near(-51, extent(span, 2)[0])
    near(-51, extent(trestle, 2)[1])
    assert extent(trestle, 2)[0] <= -400
    support_x = extent(trestle, 0)
    assert max(map(abs, support_x)) < 100, support_x
    span_tree = surface(span)
    trestle_tree = surface(trestle)
    for y in (-101, 0, 101):
        underside = span_tree.ray_cast((-110, y, -80), (0, 0, 1), 60)[0]
        assert underside is not None, y
        near(-51, underside.z)
        near(-51, top(trestle_tree, 0, y))
    for z in (-100, -205, -325):
        for side in (-1, 1):
            assert trestle_tree.ray_cast((-100, side*(107 + (-z-51)*.17), z),
                                         (1, 0, 0), 200)[0] is not None, z
    for side in (-1, 1):
        brace = trestle_tree.ray_cast((side*80, side*25, -235), (-side, 0, 0), 80)[0]
        assert brace is not None and 27 < side*brace.x < 29, (side, brace)


def check_drawbridge_sweep(span, bank, trestle):
    scene = bpy.context.scene
    gate = bpy.data.objects['FortGatehouse']
    rig = gate.parent
    assert rig.animation_data.action.name == 'GateCycle'
    assert (scene.frame_start, scene.frame_end) == (1, 152)
    leaf = gate.vertex_groups['Bridge'].index
    indices = {v.index for v in gate.data.vertices
               if any(g.group == leaf and g.weight > .99 for g in v.groups)}
    faces = [p.vertices[:] for p in gate.data.polygons if all(i in indices for i in p.vertices)]
    fixed = [assembled(span, 888, 27), assembled(bank, 1263, 27)]
    fixed += [assembled(trestle, y, 27) for y in (748, 1028)]
    edge = fixed[0].ray_cast((0, -620, 22), (0, -1, 0), 30)[0].y
    minimum = float('inf')
    for frame in range(1, 153):
        scene.frame_set(frame)
        evaluated = gate.evaluated_get(bpy.context.evaluated_depsgraph_get())
        coords = vertices(evaluated)
        leaf_tree = surface(gate, coords, faces)
        assert all(not leaf_tree.overlap(tree) for tree in fixed), frame
        clearance = min(coords[i].y for i in indices) - edge
        assert clearance > 0, (frame, clearance)
        minimum = min(minimum, clearance)
        if frame == 23:
            near(1.6, clearance, .15)
            near(27, max(coords[i].z for i in indices))
            near(278, max(coords[i].x for i in indices) -
                           min(coords[i].x for i in indices))
    print('GateCycle: no bridge intersection in 152 poses, %.2f cm minimum cut clearance' % minimum)


def check_high_walk(high, wall, low):
    for axis, radius in ((0, 250), (1, 85)):
        actual = extent(high, axis)
        assert actual == extent(low, axis)
        near(-radius, actual[0])
        near(radius, actual[1])
    near(0, extent(high, 2)[0])
    near(720, top(surface(wall), 248, 0))
    tree = surface(high)
    for x in (-247, -100, 0, 100, 247):
        near(720, top(tree, x, 0))
    for x in (-55, 0, 55):
        assert tree.ray_cast((x, -100, 562), (0, 1, 0), 200)[0] is None
    for x in (-230, 230):
        assert tree.ray_cast((x, -100, 60), (0, 1, 0), 200)[0] is not None
    near(extent(low, 2)[1] + 240, extent(high, 2)[1])
    assert list(fit_towers((('FortTowerHigh', -5, 0, 0), ('FortWalkBridgeHigh', 0, 0, 0),
                           ('FortTowerHigh', 5, 0, 0)))) == [
        ('FortTowerHighEnd', -5, 0, 0), ('FortWalkBridgeHigh', 0, 0, 0),
        ('FortTowerHighEnd', 5, 0, 180)]


objects = bpy.data.objects
names = ('FortGateBridgeSpan', 'FortGateBridgeBank', 'FortGateBridgeTrestle', 'FortWalkBridgeHigh')
for name in names:
    assert name in objects, ('missing authoring mesh', name)
for name, materials in zip(names, ({'Cedar', 'Iron'},)*3 + ({'Ashlar', 'Limestone', 'Paving'},)):
    obj = objects[name]
    assert obj.type == 'MESH' and len(obj.data.uv_layers) > 0, name
    assert set(obj.data.materials.keys()) == materials, name

span, bank, trestle, high = map(objects.__getitem__, names)
check_timber_route(span, bank, trestle)
check_drawbridge_sweep(span, bank, trestle)
check_high_walk(high, objects['FortWallHigh'], objects['FortWalkBridge'])
print('OBERSTADT_GEOMETRY_OK 4 modular meshes, deck grade and clearance, bracing, high wall joints')
