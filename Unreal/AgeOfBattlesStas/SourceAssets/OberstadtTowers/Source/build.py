"""Build the Oberstadt towers in centimetres from the two existing asset kits."""
import argparse
import math
from pathlib import Path
import sys

import bpy
from mathutils import Euler, Vector


ROOT = Path(__file__).resolve().parents[1]
ANTIQUITY = ROOT.parent / "AntiqueFortress" / "AntiqueFortress.blend"
ROYAL = ROOT.parent / "RoyalCastle"
SQUARE_SLOTS = ("Ashlar", "Limestone", "Paving")
ROUND_SLOTS = (*SQUARE_SLOTS, "Cedar", "Iron", "Slate")


class Model:
    def __init__(self):
        self.vertices = []
        self.faces = []
        self.materials = []
        self.uv = []
        self.smooth = []
        self.groups = {}
        self.group = ""
        self.welded = {}

    def add(self, vertices, faces, material, *, uv=None, smooth=False, weld=False,
            mirror_uv=False, vertex_ids=None):
        remap = []
        for i, point in enumerate(vertices):
            point = tuple(round(v, 5) for v in point)
            key = vertex_ids[i] if vertex_ids is not None else point
            index = self.welded.get(key) if weld else None
            if index is None:
                index = len(self.vertices)
                self.vertices.append(point)
                if weld:
                    self.welded[key] = index
            remap.append(index)
        self.groups.setdefault(self.group, set()).update(remap)
        for i, face in enumerate(faces):
            self.faces.append(tuple(remap[f] for f in face))
            self.materials.append(material)
            self.smooth.append(smooth)
            points = [vertices[j] for j in face]
            self.uv.append(uv[i] if uv is not None else projected_uv(points, mirror_uv))

    def solid(self, levels, material, *, turn=0, open_sides=(), caps=True):
        vertices = [xy_turn(x, y, z, turn) for z, rectangle in levels for x, y in rectangle]
        faces = [(3, 2, 1, 0), tuple(range(len(vertices) - 4, len(vertices)))] if caps else []
        for ring in range(0, len(vertices) - 4, 4):
            for j in range(4):
                if j not in open_sides:
                    k = (j + 1) % 4
                    faces.append((ring + j, ring + k, ring + k + 4, ring + j + 4))
        self.add(vertices, faces, material, weld=not caps, mirror_uv=True)

    def box(self, x, y, z, material, *, turn=0, chamfer=0, open_sides=()):
        x0, x1 = x
        y0, y1 = y
        z0, z1 = z
        levels = [(z0, rectangle(x, y))]
        if chamfer:
            # Keep all corner allocations flush at the modular seams.
            top_x = (x0 if 0 in x else x0 + chamfer, x1 - chamfer)
            top_y = (y0 if 0 in y else y0 + chamfer, y1 - chamfer)
            levels.append((z1 - chamfer, rectangle(x, y)))
            levels.append((z1, rectangle(top_x, top_y)))
        else:
            levels.append((z1, rectangle(x, y)))
        self.solid(levels, material, turn=turn, open_sides=open_sides)

    def object(self, name, slots, collection):
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata(self.vertices, [], self.faces)
        mesh.update()
        for material in slots:
            mesh.materials.append(bpy.data.materials[material])
        uv = mesh.uv_layers.new(name="SurfaceUV")
        for polygon, material, smooth, coords in zip(mesh.polygons, self.materials, self.smooth, self.uv):
            polygon.material_index = slots.index(material)
            polygon.use_smooth = smooth
            for index, value in zip(polygon.loop_indices, coords):
                uv.data[index].uv = value
        obj = bpy.data.objects.new(name, mesh)
        collection.objects.link(obj)
        for group, indices in self.groups.items():
            obj.vertex_groups.new(name=group).add(sorted(indices), 1, "REPLACE")
        return obj


def rectangle(x, y):
    return [(x[0], y[0]), (x[1], y[0]), (x[1], y[1]), (x[0], y[1])]


def prism(model, outline, z, material, turn, *, omit=()):
    count = len(outline)
    points = [xy_turn(x, y, height, turn) for height in z for x, y in outline]
    faces = [tuple(reversed(range(count))), tuple(range(count, 2 * count))]
    for i in range(count):
        j = (i + 1) % count
        if i not in omit:
            faces.append((i, j, j + count, i + count))
    model.add(points, faces, material, weld=bool(omit), mirror_uv=True,
              vertex_ids=[(z[0], *point) for point in points])


def xy_turn(x, y, z, turn):
    xy = ((x, y), (-y, x), (-x, -y), (y, -x))
    return (*xy[turn], z)


def projected_uv(points, mirror):
    a, b, c = map(Vector, points[:3])
    normal = (b - a).cross(c - a)
    if abs(normal.z) >= max(abs(normal.x), abs(normal.y)):
        return [((abs(x) if mirror else x) / 320, (abs(y) if mirror else y) / 320) for x, y, _ in points]
    if abs(normal.x) > abs(normal.y):
        return [((abs(y) if mirror else y) / 320, z / 320) for _, y, z in points]
    return [((abs(x) if mirror else x) / 320, z / 320) for x, _, z in points]


def square_body(model, turns, quarter):
    # The uninterrupted paving and all four skins share vertices in the assembled mesh.
    # Each quarter includes exactly two interior closure faces along the dimensional axes.
    profile = (
        (0, 500, "Limestone"),
        (18, 500, "Limestone"),
        (24, 497, "Ashlar"),
        (1588, 497, "Ashlar"),
        (1610, 500, "Limestone"),
        (1622, 506, "Limestone"),
        (1630, 506, "Ashlar"),
        (1664, 531, "Ashlar"),
        (1679, 531, "Limestone"),
        (1692, 543, "Limestone"),
        (1703, 543, "Ashlar"),
        (1709, 540, "Paving"),
        (1718, 543, "Paving"),
    )

    def ring(z, reach):
        return z, rectangle((0, reach), (0, reach))

    for turn in turns:
        for (z0, outer0, material), (z1, outer1, _) in zip(profile, profile[1:]):
            model.group = "Crown courses" if z0 >= 1588 else "Solid shaft"
            model.solid((ring(z0, outer0), ring(z1, outer1)), material, turn=turn,
                        caps=False, open_sides=() if quarter else (0, 3))
        for index, face in ((0, (3, 2, 1, 0)), (-1, (0, 1, 2, 3))):
            z, reach, material = profile[index]
            model.group = "Paved platform" if index == -1 else "Solid shaft"
            model.add([xy_turn(x, y, z, turn) for x, y in ring(z, reach)[1]], [face],
                      material, weld=True, mirror_uv=True)


def square_details(model, turn, quarter):
    def box(x, y, z, material, **options):
        model.box(x, y, z, material, turn=turn, **options)

    model.group = "Dressed corner quoins"
    for course in range(31):
        length_x, length_y = (58, 34) if course % 2 == 0 else (34, 58)
        bottom = 23 + 50 * course
        box((501 - length_x, 501), (501 - length_y, 501), (bottom, bottom + 47),
            "Limestone", chamfer=1.1)

    model.group = "Masonry corbels"
    for distance in (65, 193, 321, 449):
        for swap in (False, True):
            bottom = rectangle((distance - 21, distance + 21), (493, 500))
            top = rectangle((distance - 24, distance + 24), (493, 532))
            if swap:
                bottom = [(y, x) for x, y in reversed(bottom)]
                top = [(y, x) for x, y in reversed(top)]
            model.solid(((1631, bottom), (1667, top)), "Limestone", turn=turn)

    # L-shaped runs leave only the two intended modular seam faces on a quarter.
    model.group = "Parapet"
    for z, rise, material in ((1718, 44, "Ashlar"), (1762, 8.5, "Limestone")):
        parapet = [(0, 514), (514, 514), (514, 0), (543, 0), (543, 543), (0, 543)]
        prism(model, parapet, (z, z + rise), material, turn, omit=() if quarter else (2, 5))
    model.group = "Merlons"
    for z, rise, material in ((1770.5, 46, "Ashlar"), (1816.5, 7, "Limestone")):
        for start, stop in ((0, 33), (95, 160), (224, 289), (352, 417)):
            end_y, end_x = ((3,), (0,)) if start == 0 and not quarter else ((), ())
            prism(model, rectangle((start, stop), (514, 543)), (z, z + rise), material, turn, omit=end_y)
            prism(model, rectangle((514, 543), (start, stop)), (z, z + rise), material, turn, omit=end_x)
        corner = [(484, 514), (514, 514), (514, 484), (543, 484), (543, 543), (484, 543)]
        prism(model, corner, (z, z + rise), material, turn)


def square(quarter):
    model = Model()
    turns = range(1 if quarter else 4)
    square_body(model, turns, quarter)
    for turn in turns:
        square_details(model, turn, quarter)
    if quarter:
        model.vertices = [(x - 250, y - 250, z) for x, y, z in model.vertices]
    return model


def polar_ring(radius, z):
    return [(radius * math.cos(angle * math.tau / 32), radius * math.sin(angle * math.tau / 32), z)
            for angle in range(32)]


def drum(model):
    # Match the donor's 32-sided rings. The inward return leaves the floor usable.
    profile = ((240, 0), (240, 1708), (205, 1708), (205, 1700))
    model.group = "Blind cylindrical drum"
    for (low_radius, bottom), (high_radius, top) in zip(profile, profile[1:]):
        points = polar_ring(low_radius, bottom) + polar_ring(high_radius, top)
        faces = [(i, (i + 1) % 32, (i + 1) % 32 + 32, i + 32) for i in range(32)]
        if low_radius == high_radius:
            # One UV seam, with donor's approximate 3.2 m masonry tile density.
            circumference = math.tau * low_radius
            uv = [tuple((circumference * j / 32 / 320, h / 320) for j, h in
                        ((i, bottom), (i + 1, bottom), (i + 1, top), (i, top))) for i in range(32)]
        else:
            uv = None
        model.add(points, faces, "Ashlar", uv=uv, smooth=low_radius == high_radius, weld=True)
    model.add(polar_ring(240, 0), [tuple(reversed(range(32)))], "Ashlar", weld=True)
    model.group = "Gallery floor"
    model.add(polar_ring(205, 1700), [tuple(range(32))], "Paving", weld=True)


def round_tower(donor):
    model = Model()
    drum(model)
    mesh = donor.data
    world = [donor.matrix_world @ vertex.co for vertex in mesh.vertices]
    uv = mesh.uv_layers.active.data
    for polygon in mesh.polygons:
        material = mesh.materials[polygon.material_index].name.split(".")[0]
        points = [world[i] for i in polygon.vertices]
        low = min(point.z for point in points)
        if low < 9.879 or (material == "Ashlar" and low < 10):
            # Old slits, socket faces, wall arches, and the donor's old floor.
            continue
        model.group = {
            "Ashlar": "RoyalCastle gallery and piers",
            "Limestone": "RoyalCastle gallery mouldings",
            "Cedar": "RoyalCastle eaves",
            "Slate": "RoyalCastle stepped roof",
            "Iron": "RoyalCastle finial",
        }[material]
        model.add([(p.x * 100, p.y * 100, p.z * 100 + 720) for p in points],
                  [tuple(range(len(points)))], material,
                  uv=[[tuple(uv[i].uv) for i in polygon.loop_indices]],
                  smooth=polygon.use_smooth, weld=True, vertex_ids=tuple(polygon.vertices))
    return model


def load_materials():
    with bpy.data.libraries.load(str(ANTIQUITY)) as (_, target):
        target.materials = list(ROUND_SLOTS[:-1])
    slate = bpy.data.materials.new("Slate")
    slate.diffuse_color = (.27, .30, .34, 1)
    slate.use_nodes = True
    nodes = slate.node_tree.nodes
    texture = nodes.new("ShaderNodeTexImage")
    texture.image = bpy.data.images.load(str(ROYAL / "Source" / "Slate.png"))
    texture.image.pack()
    shader = nodes["Principled BSDF"]
    shader.inputs["Roughness"].default_value = .8
    slate.node_tree.links.new(texture.outputs["Color"], shader.inputs["Base Color"])


def export(obj, output):
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.export_scene.fbx(filepath=str(output / (obj.name + ".fbx")), use_selection=True,
                             axis_forward="-Y", axis_up="Z", apply_unit_scale=True,
                             apply_scale_options="FBX_SCALE_UNITS", mesh_smooth_type="FACE",
                             bake_anim=False, path_mode="STRIP")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-dir", type=Path, default=ROOT)
    options = parser.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    output = options.output_dir.resolve()
    models = output / "Models"
    models.mkdir(parents=True, exist_ok=True)

    bpy.ops.wm.read_factory_settings(use_empty=True)
    scratch = bpy.context.scene
    bpy.ops.import_scene.fbx(filepath=str(ROYAL / "Models" / "TowerRoundHigh.fbx"))
    donor, = (obj for obj in bpy.context.selected_objects if obj.type == "MESH")
    round_model = round_tower(donor)
    bpy.data.objects.remove(donor, do_unlink=True)
    bpy.data.orphans_purge(do_recursive=True)
    load_materials()

    specs = (
        ("FortKeepQuarter", square(True), SQUARE_SLOTS),
        ("FortRoundBlind", round_model, ROUND_SLOTS),
        ("FortKeep2x2", square(False), SQUARE_SLOTS),
    )
    for name, model, slots in specs:
        scene = bpy.data.scenes.new(name)
        bpy.context.window.scene = scene
        scene.unit_settings.system = "METRIC"
        scene.unit_settings.scale_length = .01
        collection = bpy.data.collections.new(f"{name} source")
        scene.collection.children.link(collection)
        obj = model.object(name, slots, collection)
        export(obj, models)

    bpy.data.scenes.remove(scratch)
    for screen in bpy.data.screens:
        for area in screen.areas:
            if area.type == "VIEW_3D":
                space = area.spaces.active
                space.clip_end = 80000
                space.shading.color_type = "MATERIAL"
                space.overlay.show_floor = False
                space.region_3d.view_distance = 3250
                space.region_3d.view_location = (0, 0, 1010)
                space.region_3d.view_rotation = Euler((math.radians(65), 0, math.radians(36))).to_quaternion()
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(output / "OberstadtTowers.blend"), compress=True)


if __name__ == "__main__":
    main()
