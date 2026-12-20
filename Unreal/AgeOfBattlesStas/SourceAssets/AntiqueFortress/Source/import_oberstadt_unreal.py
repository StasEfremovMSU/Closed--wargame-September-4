"""Install only the four Oberstadt bridge modules and rebuild their review map."""
from pathlib import Path
import sys

import unreal as ue

sys.path.insert(0, str(Path(__file__).resolve().parent))
from court_layout import fit_towers
from import_unreal import (
    BASE, MAT, ROOT, animated_gate, finish_level, import_static, spawn,
    static_mesh_options, use_legacy_fbx,
)


BRIDGES = ('FortGateBridgeSpan', 'FortGateBridgeBank', 'FortGateBridgeTrestle', 'FortWalkBridgeHigh')
HIGH_CROSSING = (
    ('FortTowerHigh', -18, 0, 0),
    ('FortWalkBridgeHigh', -13, 0, 0),
    ('FortTowerHigh', -8, 0, 0),
)


def load(path):
    asset = ue.load_asset(path)
    if not asset:
        raise RuntimeError(f'Required review asset missing: {path}')
    return asset


def place(mesh, label, position, yaw=0, scale=None, collision=True):
    actor = spawn(ue.StaticMeshActor, label, position, ue.Rotator(yaw=yaw))
    component = actor.static_mesh_component
    component.set_static_mesh(mesh)
    if scale:
        actor.set_actor_scale3d(ue.Vector(*scale))
    if not collision:
        component.set_collision_enabled(ue.CollisionEnabled.NO_COLLISION)
    return actor


def drawbridge_collision(gate, cube):
    # The original gate has no PhysicsAsset. Give its leaf a simple walk surface
    # in this level by attaching a hidden box in the horizontal reference pose.
    leaf = place(cube, 'Drawbridge collision', (0, 460, 19.5), scale=(2.76, 3.52, .15))
    component = leaf.static_mesh_component
    component.set_mobility(ue.ComponentMobility.MOVABLE)
    component.set_hidden_in_game(True)
    component.set_visibility(False)
    leaf.attach_to_component(gate.skeletal_mesh_component, 'Bridge',
                             ue.AttachmentRule.KEEP_WORLD, ue.AttachmentRule.KEEP_WORLD,
                             ue.AttachmentRule.KEEP_WORLD, False)


def terrain(cube):
    field = '/BattleScenery/'
    earth = load(field + 'Materials/MI_Field_Earth')
    turf = load(field + 'Materials/MI_Field_Turf')
    stone = load(field + 'Materials/MI_Field_Stone')
    paving = load(MAT + '/M_FortPaving')
    field_meshes = {name: load(field + 'Meshes/' + name) for name in (
        'ReviewGround', 'CliffCorner', 'CliffLedge', 'FieldBoulder', 'FieldFlints',
        'DryThorn', 'HazelShrub', 'MeadowTuft', 'Scree',
    )}

    def block(label, x, y, z, material):
        intervals = (x, y, z)
        centre = tuple((low + high) / 2 for low, high in intervals)
        size = tuple((high - low) / 100 for low, high in intervals)
        placed = place(cube, label, centre, scale=size)
        placed.static_mesh_component.set_material(0, material)

    # Keep the trench open. The masonry and the opposite turf sit on separate banks.
    place(field_meshes['ReviewGround'], 'Ravine floor', (0, 0, -343), scale=(4.25, 4.25, 1))
    block('Fortress bedrock', (-2380, 625), (-1240, 282), (-350, -7), stone)
    block('Fortress paving', (-2260, 510), (-1030, 282), (-7, 0), paving)
    block('Far bank soil', (-815, 1230), (1349, 2440), (-350, -11), earth)
    block('Far bank grade', (-810, 1225), (1349, 2435), (-11, 0), turf)
    block('Ramp bearing', (-161, 161), (1278, 1354), (-350, -42), stone)
    block('Gate sill', (-126, 126), (228, 284), (0, 11), paving)

    # Screen the exposed faces with the existing cliff meshes without adding
    # collision to the narrow foot route or to the timber frame.
    for name, position, yaw, scale in (
        ('CliffCorner', (-2070, 222, -370), 4, (1.25, 1.06, .71)),
        ('CliffLedge', (-1375, 245, -371), -3, (1.17, .9, .83)),
        ('CliffLedge', (-745, 192, -367), 12, (1.15, 1.13, .80)),
        ('CliffLedge', (-275, 181, -365), 5, (.60, .86, .73)),
        ('CliffLedge', (52, 220, -372), 5, (.55, .81, .70)),
        ('CliffCorner', (345, 214, -375), -12, (.87, .92, .74)),
        ('CliffLedge', (575, -145, -400), 105, (1.13, .88, .68)),
        ('CliffLedge', (593, -738, -368), 89, (1.10, .96, .82)),
        ('CliffCorner', (-622, 1350, -372), 179, (.86, 1.08, .74)),
        ('CliffLedge', (-276, 1380, -366), 168, (.66, .91, .79)),
        ('CliffLedge', (302, 1382, -364), 185, (.63, .85, .82)),
        ('CliffLedge', (680, 1380, -370), 172, (.92, .93, .83)),
        ('CliffCorner', (1152, 1399, -372), 195, (.85, .90, .72)),
        ('CliffLedge', (1204, 1793, -370), -96, (1.23, .86, .84)),
    ):
        place(field_meshes[name], 'Ravine face', position, yaw, scale, collision=False)

    for name, position, yaw, scale in (
        ('FieldBoulder', (-210, 1351, -8), 75, (.87, .8, .83)),
        ('FieldBoulder', (205, 1379, -8), 18, (.72, .76, .68)),
        ('FieldBoulder', (1000, 1433, -6), 91, (1.55, .91, .8)),
        ('FieldFlints', (-155, 1414, 0), 25, (1, 1, .6)),
        ('FieldFlints', (155, 1421, 0), 86, (1, 1, .7)),
        ('Scree', (539, 711, -350), 12, (1.34, 1.19, 1.1)),
        ('Scree', (-490, 967, -354), 168, (1.05, 1.16, 1)),
        ('Scree', (-1640, 540, -349), 65, (1.33, 1.15, .95)),
        ('DryThorn', (377, 339, -36), 135, (.75, .85, 1.02)),
        ('HazelShrub', (-509, 1480, -14), 92, (1.02, .87, .97)),
        ('HazelShrub', (481, 1473, -14), 18, (.81, .87, .79)),
        ('HazelShrub', (888, 1614, -10), 66, (1.13, .98, 1.15)),
        ('MeadowTuft', (-269, 1520, -2), 66, (.91, .82, .58)),
        ('MeadowTuft', (279, 1539, -2), 265, (1.06, .99, .75)),
        ('MeadowTuft', (653, 1523, -2), 175, (1.23, 1.09, .66)),
        ('MeadowTuft', (-662, 1478, -2), 20, (.84, .99, .67)),
        ('MeadowTuft', (-334, 621, -350), 45, (.9, 1.01, .82)),
        ('MeadowTuft', (272, 945, -351), 125, (.84, .92, .66)),
    ):
        place(field_meshes[name], name, position, yaw, scale, collision=False)


def review_map(meshes):
    world = ue.EditorLoadingAndSavingUtils.new_blank_map(False)
    cube = load('/Engine/BasicShapes/Cube')
    terrain(cube)
    gate = animated_gate(load(BASE + '/FortGatehouse'), load(BASE + '/GateCycle'), 2.85)
    drawbridge_collision(gate, cube)
    for name, label, position in (
        ('FortGateBridgeSpan', 'Timber span', (0, 888, 27)),
        ('FortGateBridgeBank', 'Sloping bank landing', (0, 1263, 27)),
        ('FortGateBridgeTrestle', 'Trestle below gate end', (0, 748, 27)),
        ('FortGateBridgeTrestle', 'Trestle below bank end', (0, 1028, 27)),
    ):
        place(meshes[name], label, position, yaw=90)
    for name, x, y, yaw in fit_towers(HIGH_CROSSING):
        place(meshes.get(name) or load(BASE + '/' + name), name, (100 * x, -100 * y, 0), yaw=-yaw)
    finish_level(world, 'OberstadtBridges', ue.Vector(2130, 3660, 1780), ue.Vector(-555, 500, 290),
                 review_ground=False, field_of_view=50)


def main():
    use_legacy_fbx()
    materials = {name: load(MAT + '/M_Fort' + name) for name in (
        'Cedar', 'Iron', 'Ashlar', 'Limestone', 'Paving',
    )}
    ui = static_mesh_options()
    meshes = {name: import_static(ROOT / 'Models' / (name + '.fbx'), materials, ui) for name in BRIDGES}
    review_map(meshes)
    print('BRIDGE_INSTALL_OK', ', '.join(meshes), '/BattleScenery/Maps/OberstadtBridges')


if __name__ == '__main__':
    main()
