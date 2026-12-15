"""Verify the saved library or, with -- --fbx, independently re-import all FBXs."""
import math
from pathlib import Path
import sys

import bpy
from mathutils.bvhtree import BVHTree


ROOT = Path(__file__).resolve().parents[1]
NAMES = ("FortKeepQuarter", "FortKeep2x2", "FortRoundBlind")
SQUARE = ("Ashlar", "Limestone", "Paving")
ROUND = (*SQUARE, "Cedar", "Iron", "Slate")


def close(actual, expected, tolerance=.075):
    assert abs(actual - expected) <= tolerance, (actual, expected)


def bounds(points, limits):
    for axis, (low, high) in enumerate(limits):
        close(min(p[axis] for p in points), low)
        close(max(p[axis] for p in points), high)


def geometry(obj, scale=1):
    bpy.context.view_layer.update()
    mesh = obj.evaluated_get(bpy.context.evaluated_depsgraph_get()).data
    points = [tuple(round(float(c), 4) for c in obj.matrix_world @ v.co * scale) for v in mesh.vertices]
    faces = [list(p.vertices) for p in mesh.polygons]
    assert faces and mesh.validate() is False, obj.name
    assert mesh.uv_layers.active and len(mesh.uv_layers.active.data) == len(mesh.loops), obj.name
    uv = mesh.uv_layers.active.data
    for polygon in mesh.polygons:
        loops = list(polygon.loop_indices)
        assert any((uv[i].uv - uv[loops[0]].uv).length > .0001 for i in loops[1:]), (obj.name, polygon.index)
    materials = tuple(m.name.split(".")[0] for m in mesh.materials)
    assert {p.material_index for p in mesh.polygons} == set(range(len(materials))), obj.name
    return points, faces, materials


def tree(points, faces):
    return BVHTree.FromPolygons(points, faces)


def joined_quarters(points, faces):
    vertices, polygons = [], []
    for corner in range(4):
        offset = len(vertices)
        for px, py, z in points:
            x, y = px + 250, py + 250
            x, y = ((x, y), (-y, x), (-x, -y), (y, -x))[corner]
            vertices.append((x, y, z))
        polygons.extend([i + offset for i in face] for face in faces)
    return vertices, polygons


def square_deck(vertices, faces):
    bounds(vertices, ((-543, 543), (-543, 543), (0, 1823.5)))
    surface = tree(vertices, faces)
    for x in (-490, -251, -.1, 0, .1, 251, 490):
        for y in (-490, -251, -.1, 0, .1, 251, 490):
            hit = surface.ray_cast((x, y, 1840), (0, 0, -1), 200)[0]
            assert hit is not None, (x, y, "open deck")
            close(hit.z, 1718)
    for height in (1719, 1760, 1815):
        for midline in (-480, -.1, 0, .1, 480):
            assert surface.ray_cast((-497, midline, height), (1, 0, 0), 994)[0] is None
            assert surface.ray_cast((midline, -497, height), (0, 1, 0), 994)[0] is None
    for edge in (-529, 529):
        for sample in (-516, -385, -257, -128, 0, 128, 257, 385, 516):
            for x, y in ((edge, sample), (sample, edge)):
                hit = surface.ray_cast((x, y, 1850), (0, 0, -1), 150)[0]
                assert hit is not None and hit.z >= 1816, (x, y, "missing merlon")
        for sample in (-450, -320, -190, -65, 65, 190, 320, 450):
            for x, y in ((edge, sample), (sample, edge)):
                hit = surface.ray_cast((x, y, 1850), (0, 0, -1), 150)[0]
                assert hit is not None and 1760 < hit.z < 1780, (x, y, "missing crenel")


def round_tower(vertices, faces):
    bounds(vertices, ((-300, 300), (-300, 300), (0, 2165)))
    surface = tree(vertices, faces)
    for x, y in ((0, 0), (150, 100), (-135, 125), (-150, -110), (120, -150)):
        hit = surface.ray_cast((x, y, 1840), (0, 0, -1), 200)[0]
        assert hit is not None, (x, y, "missing gallery floor")
        close(hit.z, 1700)
    for z in (2, 42, 960, 1200, 1450, 1520, 1580, 1630, 1699):
        for i in range(120):
            a = math.tau * i / 120
            x, y = math.cos(a), math.sin(a)
            hit = surface.ray_cast((x * 290, y * 290, z), (-x, -y, 0), 70)[0]
            assert hit is not None and 238.7 < hit.xy.length < 240.1, (a, z, hit)
    for i in range(10):
        for pier in (True, False):
            a = math.tau * (i + (0 if pier else .5)) / 10
            x, y = math.cos(a), math.sin(a)
            hit = surface.ray_cast((x * 295, y * 295, 1880), (-x, -y, 0), 105)[0]
            assert (hit is not None) == pier, (i, pier)
    for x, height in ((0, 2165), (10, 2148), (60, 2107), (140, 2045), (220, 1983), (299, 1920.7)):
        hit = surface.ray_cast((x, 0, 2220), (0, 0, -1), 350)[0]
        assert hit is not None, (x, "missing roof")
        close(hit.z, height, 1.8)


def check_drum_uv_seam(obj, vertices):
    mesh = obj.evaluated_get(bpy.context.evaluated_depsgraph_get()).data
    uv = mesh.uv_layers.active.data
    ashlar = next(i for i, material in enumerate(mesh.materials) if material.name == "Ashlar")
    for radius, wraps in ((240, 5), (205, 4)):
        seam = [float(uv[i].uv.x)
                for face in mesh.polygons if face.material_index == ashlar
                and max(vertices[j][2] for j in face.vertices) == 1708
                and min(vertices[j][2] for j in face.vertices) < 1708
                for i in face.loop_indices
                if vertices[mesh.loops[i].vertex_index][:2] == (radius, 0)]
        assert seam, (radius, "missing UV seam")
        close(min(seam), 0, .001)
        close(max(seam), wraps, .001)


def check(name, obj, scale):
    for value in obj.location:
        close(value, 0)
    vertices, faces, materials = geometry(obj, scale)
    assert materials == (ROUND if name == NAMES[2] else SQUARE), (name, materials)
    if name == NAMES[2]:
        round_tower(vertices, faces)
        check_drum_uv_seam(obj, vertices)
    elif name == NAMES[0]:
        bounds(vertices, ((-250, 293), (-250, 293), (0, 1823.5)))
        square_deck(*joined_quarters(vertices, faces))
    else:
        for face in faces:
            assert not any(all(vertices[i][axis] == 0 for i in face) for axis in (0, 1)), ("internal wall", face)
        square_deck(vertices, faces)


if "--fbx" in sys.argv:
    for name in NAMES:
        fbx = ROOT / "Models" / (name + ".fbx")
        assert fbx.is_file(), f"Missing generated model {fbx.name}"
        bpy.ops.wm.read_factory_settings(use_empty=True)
        bpy.ops.import_scene.fbx(filepath=str(fbx))
        meshes = [obj for obj in bpy.context.selected_objects if obj.type == "MESH"]
        assert len(meshes) == 1, (name, meshes)
        check(name, meshes[0], 100)
else:
    for name in NAMES:
        assert name in bpy.data.objects, f"Missing authored tower {name}"
    for name in NAMES:
        bpy.context.window.scene = bpy.data.scenes[name]
        close(bpy.context.scene.unit_settings.scale_length, .01, 1e-8)
        obj = bpy.data.objects[name]
        assert len(obj.users_collection) == 1 and obj.users_collection[0].name == f"{name} source"
        check(name, obj, 1)
    for name in ROUND:
        images = [node.image for node in bpy.data.materials[name].node_tree.nodes if node.type == "TEX_IMAGE"]
        assert len(images) == (1 if name == "Slate" else 3), (name, images)
        assert all(image and image.packed_file and min(image.size) >= 512 for image in images), name
print("OBERSTADT_TOWER_GEOMETRY_OK square joins, deck clearance, closed drum, ten openings, roof and material UVs")
