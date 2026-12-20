"""Render assembled Oberstadt bridge modules from the open AntiqueFortress.blend."""
import math
import os
from pathlib import Path
import random

import bpy
from mathutils import Vector
from mathutils.noise import noise_vector


KIT = Path(__file__).resolve().parents[1]
OUT = Path(os.environ.get("AOB_FORT_PREVIEWS", str(KIT / "Previews")))
SCENERY = Path(os.environ.get(
    "AOB_SCENERY_BLEND", str(KIT.parent / "BattleScenery" / "FieldScenery.blend")
))
REQUIRED = (
    "GateRig", "FortGatehouse", "FortWall", "FortWallHigh",
    "FortTowerEnd", "FortTowerHighEnd", "FortGateBridgeSpan",
    "FortGateBridgeBank", "FortGateBridgeTrestle", "FortWalkBridgeHigh",
)
LANDSCAPE = ("WoodEdgeSparse", "WoodEdgeDense", "MeadowTuft", "Scree", "CliffCorner")


def coords(metres):
    return Vector(metres) * 100


def place(scene, source, position, yaw=0, scale=1):
    actor = source.copy()
    scene.collection.objects.link(actor)
    actor.location = coords(position)
    actor.rotation_euler = (0, 0, math.radians(yaw))
    actor.scale = (scale,) * 3
    return actor


def terrain_material(name, colors, stretch, roughness, bump_height):
    material = bpy.data.materials.new(name)
    material.use_nodes = True
    nodes = material.node_tree.nodes
    link = material.node_tree.links.new
    shader = nodes["Principled BSDF"]
    texture = nodes.new("ShaderNodeTexCoord")
    mapping = nodes.new("ShaderNodeVectorMath")
    mapping.operation = "MULTIPLY"
    mapping.inputs[1].default_value = stretch
    link(texture.outputs["Object"], mapping.inputs[0])
    strata = nodes.new("ShaderNodeTexNoise")
    strata.inputs["Scale"].default_value = 1
    strata.inputs["Detail"].default_value = 5
    strata.inputs["Roughness"].default_value = .7
    link(mapping.outputs[0], strata.inputs["Vector"])
    tone = nodes.new("ShaderNodeValToRGB")
    for stop, (position, color) in zip(tone.color_ramp.elements, colors[:2]):
        stop.position = position
        stop.color = (*color, 1)
    for position, color in colors[2:]:
        tone.color_ramp.elements.new(position).color = (*color, 1)
    link(strata.outputs["Fac"], tone.inputs["Fac"])
    link(tone.outputs[0], shader.inputs["Base Color"])
    grain = nodes.new("ShaderNodeTexNoise")
    grain.inputs["Scale"].default_value = .115
    grain.inputs["Detail"].default_value = 3
    link(texture.outputs["Object"], grain.inputs["Vector"])
    bump = nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = .32
    bump.inputs["Distance"].default_value = bump_height
    link(grain.outputs["Fac"], bump.inputs["Height"])
    link(bump.outputs["Normal"], shader.inputs["Normal"])
    shader.inputs["Roughness"].default_value = roughness
    return material


def relief(x, y, z=0):
    return noise_vector(Vector((x, y, z)))[0]


def shelf(scene, name, materials, width, lip, inland, grade, yaw, cut_width, footing_width=0):
    """Model a walkable terrace and the exposed strata below its irregular lip."""
    rock, turf, trail = materials
    columns = math.ceil(width / .53) + 1
    # Positive distances turn down the exposed face, negative distances run into the terrace.
    profiles = [
        (-inland, 0), (-.68 * inland, 0), (-.38 * inland, 0), (-.13 * inland, 0),
        (0, 0), (.04, -.12), (-.17, -.4), (.48, -1.02), (.25, -1.48),
        (.75, -2.55), (1.42, -4.1), (2.5, -6.25), (4.1, -8.6),
    ]
    vertices = []
    for row, (front, level) in enumerate(profiles):
        for col in range(columns):
            x = width * (col / (columns - 1) - .5)
            track = 1 - math.exp(-((x / cut_width) ** 4))
            edge = lip + track * (.92 * relief(x * .36, 1) + .38 * math.sin(x * 1.63))
            top_relief = track
            if footing_width and row < 5:
                # Keep the entire footing on the rock even where the lip wanders.
                shoulder = min(1, max(0, (abs(x) - footing_width) / 1.8))
                edge = min(edge, lip + .12 + .93 * shoulder)
                top_relief *= shoulder
            crag = relief(x * .70, row * .31, lip) + .4 * relief(x * 1.65, row * .19, yaw)
            y = edge - front - track * crag * (.22 if row < 5 else .7)
            z = grade + level + top_relief * .38 * relief(x * .39, row * .38, 2)
            if row > 4:
                z += crag * (.38 + .034 * (row - 5))
            vertices.append(coords((x, y, z)))
    faces = []
    for row in range(len(profiles) - 1):
        for col in range(columns - 1):
            start = row * columns + col
            face = (start, start + columns, start + columns + 1, start + 1)
            faces.append(face)
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(vertices, (), faces)
    mesh.update()
    mesh.materials.append(rock)
    mesh.materials.append(turf)
    mesh.materials.append(trail)
    for poly in mesh.polygons:
        row, col = divmod(poly.index, columns - 1)
        x = width * ((col + .5) / (columns - 1) - .5)
        if row < 4:
            poly.material_index = 2 if abs(x) < cut_width + .48 * relief(col * .36, row) else 1
            poly.use_smooth = True
    obj = bpy.data.objects.new(name, mesh)
    scene.collection.objects.link(obj)
    obj.rotation_euler.z = math.radians(yaw)


def scenery_materials():
    rock = terrain_material("Weathered grey limestone", [
        (.19, (.044, .049, .041)), (.80, (.36, .34, .27)),
        (.47, (.139, .144, .129)), (.58, (.214, .196, .162)),
    ], (.006, .007, .023), .93, 5)
    turf = terrain_material("Dry grass on thin chalk soil", [
        (.21, (.035, .043, .020)), (.81, (.238, .225, .108)),
        (.48, (.090, .110, .037)), (.63, (.169, .182, .064)),
    ], (.0058, .0058, .007), .99, 3)
    trail = terrain_material("Compacted flint path", [
        (.18, (.092, .074, .044)), (.78, (.366, .327, .242)),
        (.48, (.203, .172, .116)),
    ], (.009, .009, .013), .98, 3)
    return rock, turf, trail


def ravine_height(x, y):
    shoulder = 4.7 * math.exp(-((x + 25) / 11) ** 2 - ((y - 5) / 13) ** 2)
    hills = 5.2 * math.exp(-((x + 37) / 27) ** 2 - ((y - 32) / 19) ** 2)
    return -6.8 + .6 * relief(x * .09, y * .21) + shoulder + hills


def ravine_floor(scene, material, trestle_seats=()):
    name = "Rockfall and gravel below the crossing"
    axis = list(range(-100, -16, 2)) + [i / 2 for i in range(-32, 33)] + list(range(18, 102, 2))
    vertices = []
    for y in axis:
        for x in axis:
            floor = ravine_height(x, y)
            for center in trestle_seats:
                # The braced feet enter the tops of these rockfall shelves.
                seat = -3.56 - .15 * relief(x * .81, y * .46)
                edge = (x / 3.65) ** 4 + ((y - center) / 1.65) ** 4
                floor = max(floor, seat - 2.5 * edge)
            vertices.append(coords((x, y, floor)))
    width = len(axis)
    faces = [(i, i + 1, i + width + 1, i + width)
             for i in range(len(vertices) - width) if (i + 1) % width]
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(vertices, (), faces)
    mesh.update()
    mesh.materials.append(material)
    obj = bpy.data.objects.new(name, mesh)
    scene.collection.objects.link(obj)


def lighting(scene, eye, look, lens):
    sky = bpy.data.worlds.new("Dry air above the valley")
    sky.use_nodes = True
    nodes = sky.node_tree.nodes
    link = sky.node_tree.links.new
    direction = nodes.new("ShaderNodeTexCoord")
    vertical = nodes.new("ShaderNodeSeparateXYZ")
    spectrum = nodes.new("ShaderNodeValToRGB")
    spectrum.color_ramp.elements[0].position = .0
    spectrum.color_ramp.elements[0].color = (.55, .74, .87, 1)
    spectrum.color_ramp.elements[1].position = .7
    spectrum.color_ramp.elements[1].color = (.16, .33, .54, 1)
    link(direction.outputs["Normal"], vertical.inputs["Vector"])
    link(vertical.outputs["Z"], spectrum.inputs["Fac"])
    link(spectrum.outputs["Color"], nodes["Background"].inputs["Color"])
    nodes["Background"].inputs["Strength"].default_value = .56
    scene.world = sky

    light = bpy.data.lights.new("Late morning sun", "SUN")
    light.energy = 2.85
    light.color = (1, .9, .75)
    light.angle = math.radians(4)
    sun = bpy.data.objects.new(light.name, light)
    sun.rotation_euler = Vector((-5, 6, -8)).to_track_quat("-Z", "Y").to_euler()
    scene.collection.objects.link(sun)

    data = bpy.data.cameras.new("Review camera")
    cam = bpy.data.objects.new(data.name, data)
    scene.collection.objects.link(cam)
    cam.location = coords(eye)
    cam.rotation_euler = (coords(look) - cam.location).to_track_quat("-Z", "Y").to_euler()
    data.lens = lens
    data.clip_end = 20000
    scene.camera = cam


def setup(name, eye, look, lens):
    scene = bpy.data.scenes.new(name)
    bpy.context.window.scene = scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.scale_length = .01
    scene.frame_start = 1
    scene.frame_end = 152
    scene.render.fps = 24
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 40
    scene.cycles.use_denoising = True
    scene.render.resolution_x = 1600
    scene.render.resolution_y = 1080
    scene.render.image_settings.file_format = "JPEG"
    scene.render.image_settings.quality = 94
    scene.view_settings.view_transform = "Filmic"
    scene.view_settings.look = "Medium High Contrast"
    scene.view_settings.exposure = .20
    lighting(scene, eye, look, lens)
    return scene


def dress_gate(scene, field):
    rng = random.Random(127)
    for x, y, z, scale in (
        (-15, 2.5, -.15, 90), (-12, 8, 0, 95), (9.5, 9.5, -.04, 100),
        (14, -17.5, -.10, 89), (-9, -19, -.10, 83),
    ):
        place(scene, field["WoodEdgeSparse"], (x, y, z), rng.uniform(0, 360), scale)
    for x, y, scale in ((-12, -9, 68), (-19, -8, 112), (-24, -1.5, 93),
                        (-22, -6.5, 100), (-31, 4, 122), (-39, 12, 153), (-55, 17, 139)):
        place(scene, field["WoodEdgeDense"], (x, y, ravine_height(x, y) - .38),
              rng.uniform(0, 360), scale)
    for x, y, z in ((3.85, -14.04, -.1), (-3.15, -13.7, -.16), (4, -2.8, .11),
                    (-4.2, -2.75, .12), (-6.2, -2.6, -.04), (7.5, -2.37, -.08),
                    (6.6, -15.7, .07), (-5.35, -15.6, -.08)):
        for _ in range(5):
            spot = (x + rng.uniform(-.54, .54), y + rng.uniform(-.34, .34), z - .05)
            place(scene, field["MeadowTuft"], spot, rng.uniform(0, 360), rng.uniform(20, 42))
    for x, y, scale in ((1.9, -8.5, 86), (-4.1, -8.75, 110), (5.8, -9.0, 124),
                        (8.4, -10.6, 126), (-6.5, -12.4, 117)):
        place(scene, field["Scree"], (x, y, ravine_height(x, y)), rng.uniform(0, 360), scale)
    for x, y, z, yaw, scale in ((-7, -4.25, -5.55, 176, 70), (6.4, -4.3, -6.45, 193, 78),
                                 (-10.9, -5, -6.35, 185, 94), (8.8, -11.34, -6.1, 21, 73)):
        place(scene, field["CliffCorner"], (x, y, z), yaw, scale)


def gate_shots(field, materials):
    scene = setup("Gate and timber crossing", (14.6, -20.8, 8.95), (-.27, -5.65, 2.67), 34)
    rig = place(scene, bpy.data.objects["GateRig"], (0, 0, 0))
    gate = place(scene, bpy.data.objects["FortGatehouse"], (0, 0, 0))
    gate.parent = rig
    gate.modifiers["Gate mechanisms"].object = rig
    rig.animation_data.action = bpy.data.actions["GateCycle"]
    for name, x, yaw in (
        ("FortWall", -5, 0), ("FortWall", 5, 0),
        ("FortTowerEnd", -10, 0), ("FortTowerEnd", 10, 180),
    ):
        place(scene, bpy.data.objects[name], (x, .1, 0), yaw)
    for name, y in (("Span", -8.88), ("Bank", -12.63), ("Trestle", -7.48), ("Trestle", -10.28)):
        place(scene, bpy.data.objects["FortGateBridge" + name], (0, y, .27), -90)
    shelf(scene, "Gatehouse cliff", materials, 39, -2.81, 24, .006, 0, 1.56, footing_width=12.8)
    shelf(scene, "Approach bank", materials, 33, 12.74, 25, 0, 180, 1.58, footing_width=1.8)
    ravine_floor(scene, materials[0], (-7.48, -10.28))
    dress_gate(scene, field)
    render(scene, "OberstadtGateLowered.jpg", 61)
    render(scene, "OberstadtGateRaised.jpg", 1)


def arch_shot(field, materials):
    scene = setup("High masonry crossing", (10.4, -23.9, 10.9), (0, .4, 4.35), 39)
    for name, x, yaw in (
        ("FortWalkBridgeHigh", 0, 0), ("FortWallHigh", -5, 0), ("FortWallHigh", 5, 0),
        ("FortTowerHighEnd", -10, 0), ("FortTowerHighEnd", 10, 180),
    ):
        place(scene, bpy.data.objects[name], (x, 0, 0), yaw)
    shelf(scene, "West limestone shoulder", materials, 32, 2.08, 21, .006, 90, 1.5, footing_width=2.8)
    shelf(scene, "East limestone shoulder", materials, 34, 2.13, 30, .006, -90, 1.5, footing_width=2.8)
    ravine_floor(scene, materials[0])
    for x, y, z, scale in ((-12.6, 8, .06, 110), (7.5, 9.4, .04, 103),
                           (-13, -3.2, .04, 82), (-30, 11, -2.57, 127),
                           (-32, 26, -1.68, 159), (-38, 28, -1.30, 169)):
        place(scene, field["WoodEdgeDense"], (x, y, z), 60 + x * 7, scale)
    rng = random.Random(211)
    for x, y in ((-3.55, -4), (-3.15, -6.1), (3.70, -5.45), (4.72, -3.60)):
        for _ in range(5):
            point = (x + rng.uniform(-.42, .42), y + rng.uniform(-.36, .36), -.04)
            place(scene, field["MeadowTuft"], point, rng.uniform(0, 360), rng.uniform(23, 45))
    for x, y, scale in ((-1.6, -2.8, 66), (1.0, -5.0, 81), (-1.8, -6.37, 115)):
        place(scene, field["Scree"], (x, y, -6.65), 60 + x * 12, scale)
    render(scene, "OberstadtHighArch.jpg", 1)


def render(scene, filename, frame):
    scene.frame_set(frame)
    scene.render.filepath = str(OUT / filename)
    bpy.ops.render.render(write_still=True)


def main():
    missing = [name for name in REQUIRED if name not in bpy.data.objects]
    if missing:
        raise RuntimeError("AntiqueFortress.blend is missing " + ", ".join(missing))
    with bpy.data.libraries.load(str(SCENERY)) as (source, imported):
        imported.objects = [name for name in LANDSCAPE if name in source.objects]
    field = {obj.name: obj for obj in imported.objects}
    if set(LANDSCAPE) - field.keys():
        raise RuntimeError("FieldScenery.blend is missing " + ", ".join(sorted(set(LANDSCAPE) - field.keys())))
    OUT.mkdir(parents=True, exist_ok=True)
    materials = scenery_materials()
    gate_shots(field, materials)
    arch_shot(field, materials)


if __name__ == "__main__":
    main()
