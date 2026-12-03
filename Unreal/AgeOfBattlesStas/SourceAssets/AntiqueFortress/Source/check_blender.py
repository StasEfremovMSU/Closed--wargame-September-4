"""Run with the saved kit open. All mesh coordinates below are centimetres."""
import bpy
from mathutils.bvhtree import BVHTree

scene = bpy.context.scene
objects = bpy.data.objects
expected = {'FortWall':(500,160), 'FortWallHigh':(500,160), 'FortWallStair':(500,160),
            'FortWallDouble':(500,500), 'FortWallLift':(500,160), 'FortWalkBridge':(500,170),
            'FortTower':(500,500), 'FortTowerHigh':(500,500), 'FortTowerLift':(500,500)}
for name,(w,d) in expected.items():
    vertices = [v.co for v in objects[name].data.vertices if v.co.z < 45]
    for axis,limit in ((0,w),(1,d)):
        span = max(v[axis] for v in vertices)-min(v[axis] for v in vertices)
        assert abs(span-limit)<5, (name, axis, span, limit)

for name in ('FortTower','FortTowerHigh','FortGatehouse'):
    vertices = [v.co for v in objects[name].data.vertices]
    cap = [v for v in vertices if v.z > max(p.z for p in vertices)-35]
    assert all(max(v[k] for v in cap)>288 and min(v[k] for v in cap)<-288 for k in (0,1)), name

gate = objects['FortGatehouse']
def group(name):
    index = gate.vertex_groups[name].index
    return [v.index for v in gate.data.vertices if any(g.group==index and g.weight>.99 for g in v.groups)]
bridge = group('Bridge')
shell = group('Frame')
# Test against the foremost masonry in the whole height swept by the moving leaf.
facade = min(gate.data.vertices[i].co.y for i in shell if 24<gate.data.vertices[i].co.z<425)
def surface(indices):
    members=set(indices)
    return [p.vertices[:] for p in gate.data.polygons if all(i in members for i in p.vertices)]

frame_faces=surface(shell)
bridge_faces=surface(bridge)
moving_faces=[bridge_faces]+[surface(group(n)) for n in ('Grille','DoorL','DoorR')]
fixed=BVHTree.FromPolygons([v.co.copy() for v in gate.data.vertices],frame_faces)
min_gap = float('inf')
for frame in range(1,153):
    scene.frame_set(frame)
    evaluated = gate.evaluated_get(bpy.context.evaluated_depsgraph_get())
    coords=[v.co.copy() for v in evaluated.data.vertices]
    previous=[]
    for name,faces in zip(('Bridge','Grille','DoorL','DoorR'),moving_faces):
        moving=BVHTree.FromPolygons(coords,faces)
        assert not fixed.overlap(moving), ('intersecting masonry',name,frame)
        assert all(not other.overlap(moving) for other in previous), ('moving parts intersect',name,frame)
        previous.append(moving)
    inner_edge = max(evaluated.data.vertices[i].co.y for i in bridge)
    min_gap = min(min_gap,facade-inner_edge)
assert min_gap>=5, min_gap
print('FORTRESS_GEOMETRY_OK 5 m bases, flared crowns, minimum bridge clearance %.1f cm over 152 frames' % min_gap)
