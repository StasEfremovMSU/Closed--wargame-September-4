"""Install the three Oberstadt tower meshes and build their UE review level."""
import math
from pathlib import Path
import random
import sys

import unreal as ue


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT.parent / 'AntiqueFortress' / 'Source'))
from import_unreal import ASSETS, TOOLS, spawn, static_mesh_options, use_legacy_fbx


PLUGIN = '/BattleScenery'
FORTRESS = PLUGIN + '/Meshes/AntiqueFortress'
DESTINATION = PLUGIN + '/Meshes/Oberstadt'
MODULES = ('FortKeepQuarter', 'FortKeep2x2', 'FortRoundBlind')


def load(path):
    asset = ue.load_asset(path)
    if not asset:
        raise RuntimeError(f'Missing dependency: {path}')
    return asset


def gallery_sockets(mesh):
    donor = load(PLUGIN + '/Meshes/RoyalCastle/TowerRoundHigh')
    for index in range(1, 5):
        name = f'Soldier{index:02}'
        original = donor.find_socket(name)
        if not original:
            raise RuntimeError(f'TowerRoundHigh is missing socket {name}')
        socket = mesh.find_socket(name)
        if socket is None:
            socket = ue.new_object(ue.StaticMeshSocket, outer=mesh)
            socket.set_editor_property('socket_name', name)
            mesh.add_socket(socket)
        socket.relative_location = original.relative_location + ue.Vector(0, 0, 720)
        socket.relative_rotation = original.relative_rotation
        socket.relative_scale = original.relative_scale


def import_mesh(file, options):
    task = ue.AssetImportTask()
    task.filename = str(file)
    task.destination_path = DESTINATION
    task.replace_existing = True
    task.automated = True
    # Save only after all imports have succeeded and their bindings are ready.
    task.save = False
    task.options = options
    task.factory = ue.FbxFactory()
    expected = f'{DESTINATION}/{file.stem}.{file.stem}'
    imported = []
    reimported = []

    def record_reimport(asset):
        if asset and asset.get_path_name() == expected:
            reimported.append(asset)

    def record_import(factory, asset):
        if factory == task.factory and asset and asset.get_path_name() == expected:
            imported.append(asset)

    # UE 5.8 AssetTools broadcasts once for any object returned by the FBX
    # factory, including the old mesh on failure. Only a successful reimport
    # has the additional notification from FReimportManager.
    events = ue.get_editor_subsystem(ue.ImportSubsystem)
    post_import = events.on_asset_post_import
    post_reimport = events.on_asset_reimport
    post_import.add_callable(record_import)
    post_reimport.add_callable(record_reimport)
    try:
        TOOLS.import_asset_tasks([task])
    finally:
        post_reimport.remove_callable(record_reimport)
        post_import.remove_callable(record_import)

    objects = task.get_objects()
    if len(objects) == 1 and isinstance(objects[0], ue.StaticMesh) and (
        objects[0] in imported or reimported.count(objects[0]) > 1
    ):
        return objects[0]
    raise RuntimeError(f'Import of {file} did not complete as {expected}. '
                       f'Task reported: {list(task.imported_object_paths)}')


def install_meshes():
    files = [ROOT / 'Models' / f'{name}.fbx' for name in MODULES]
    missing = [str(file) for file in files if not file.is_file()]
    if missing:
        raise FileNotFoundError(f'Missing tower FBX sources: {", ".join(missing)}')

    use_legacy_fbx()
    materials = {label: load(FORTRESS + '/Materials/M_Fort' + label)
                 for label in ('Ashlar', 'Limestone', 'Paving', 'Cedar', 'Iron')}
    materials['Slate'] = load(PLUGIN + '/Meshes/RoyalCastle/Materials/M_Slate')
    options = static_mesh_options()
    meshes = {file.stem: import_mesh(file, options) for file in files}
    for name, mesh in meshes.items():
        for index, slot in enumerate(mesh.static_materials):
            label = str(slot.get_editor_property('imported_material_slot_name'))
            mesh.set_material(index, materials[label])
        body = mesh.get_editor_property('body_setup')
        body.set_editor_property('collision_trace_flag', ue.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
        if name == 'FortRoundBlind':
            gallery_sockets(mesh)
        if not ASSETS.save_loaded_asset(mesh, False):
            raise RuntimeError(f'Could not save {mesh.get_path_name()}')
    return meshes


def place(mesh, label, position, folder, yaw=0, scale=(1, 1, 1), collision=True):
    actor = spawn(ue.StaticMeshActor, label, position, ue.Rotator(yaw=yaw))
    actor.set_folder_path(folder)
    actor.set_actor_scale3d(ue.Vector(*scale))
    component = actor.static_mesh_component
    component.set_static_mesh(mesh)
    if not collision:
        component.set_collision_enabled(ue.CollisionEnabled.NO_COLLISION)
    return actor


def walls():
    low = load(FORTRESS + '/FortWall')
    high = load(FORTRESS + '/FortWallHigh')

    def run(mesh, name, first, last, pieces):
        dx, dy = last[0] - first[0], last[1] - first[1]
        yaw = math.degrees(math.atan2(dy, dx))
        length = math.hypot(dx, dy) / pieces
        for piece in range(pieces):
            position = (piece + .5) / pieces
            place(mesh, f'{name} {piece + 1}', (first[0] + dx * position, first[1] + dy * position, 0),
                  'Fortress/Curtain walls', yaw, (length / 500, 1, 1))

    # Ends are buried in the adjacent shafts only far enough to seat both
    # faces of each wall. Low curtain walls leave the sunken fighting deck free.
    run(low, 'Front curtain', (-620, 320), (420, 320), 2)
    run(high, 'West return', (-807, -280), (-362, -795), 1)
    run(high, 'Rear curtain', (-36, -965), (866, -941), 2)
    run(low, 'East return', (1080, -720), (1080, -130), 1)


def landscape():
    rng = random.Random(44)
    meshes = {name: load(PLUGIN + '/Meshes/' + name) for name in (
        'ReviewGround', 'CliffCorner', 'CliffLedge', 'Ridge', 'Saddle', 'FieldBoulder',
        'Scree', 'HazelShrub', 'DryThorn', 'MeadowTuft', 'WoodEdgeDense', 'WoodEdgeSparse',
    )}
    turf, stone = (load(PLUGIN + '/Materials/MI_Field_' + name) for name in ('Turf', 'Stone'))

    def ground(label, position, scale):
        actor = place(meshes['ReviewGround'], label, position, 'Landscape/Ground', scale=scale)
        component = actor.static_mesh_component
        for slot in range(component.get_num_materials()):
            component.set_material(slot, turf)

    ground('Valley', (0, 0, -580), (7.5, 7.5, 1))
    ground('Fortress shoulder', (0, -375, .8), (.31, .28, .01))

    # The stone core provides closed terrain underneath the stock ground mesh.
    # The exposed contour is dressed with irregular cliff meshes on each side.
    core = place(load('/Engine/BasicShapes/Cube'), 'Buried bedrock', (0, -520, -326),
                 'Landscape/Ground', scale=(38.2, 30.7, 6.36))
    core.static_mesh_component.set_material(0, stone)

    def scatter(name, label, position, folder, scale, yaw=None):
        place(meshes[name], label, position, 'Landscape/' + folder,
              rng.randrange(360) if yaw is None else yaw, scale, collision=False)

    for x in range(-1890, 2130, 465):
        scatter('CliffCorner', 'Broken escarpment', (x, rng.uniform(1000, 1085), rng.uniform(-530, -493)),
                'Cliffs', (rng.uniform(.89, 1.10), rng.uniform(1.05, 1.26), rng.uniform(1.02, 1.19)),
                rng.uniform(159, 200))
        scatter('CliffLedge', 'Lower stratum', (x + 180, rng.uniform(1130, 1285), -612),
                'Cliffs', (rng.uniform(.89, 1.15), 1.05, rng.uniform(.72, .99)), rng.uniform(-22, 24))
    for x, yaw in ((-1935, 90), (1935, -90)):
        for y in range(-1910, 1010, 455):
            scatter('CliffCorner', 'Shoulder return', (x, y, rng.uniform(-562, -514)), 'Cliffs',
                    (rng.uniform(1.00, 1.20), 1.28, rng.uniform(1.11, 1.25)), yaw + rng.uniform(-19, 19))
            scatter('CliffLedge', 'Shoulder foot', (x * 1.05, y + 145, -602), 'Cliffs',
                    (rng.uniform(.93, 1.18), 1.21, rng.uniform(.75, .99)), yaw + rng.uniform(-21, 21))
    for x in range(-1890, 2025, 470):
        scatter('CliffLedge', 'Rear slope', (x, -1980, -601), 'Cliffs',
                (1, 1.18, 1.33), rng.uniform(-22, 24))

    for x in range(-1880, 1990, 164):
        scale = rng.uniform(.42, .94)
        scatter('FieldBoulder', 'Loose rock', (x, rng.uniform(1010, 1145), rng.uniform(-35, -7)), 'Footpath',
                (scale, scale, scale))
        plant = rng.choice(('HazelShrub', 'DryThorn', 'MeadowTuft'))
        scale = rng.uniform(.41, .83)
        scatter(plant, 'Scrub at the rim', (x + 23, rng.uniform(940, 1020), -8),
                'Footpath', (scale, scale, scale))
    for _ in range(25):
        scale = rng.uniform(.32, .76)
        scatter('MeadowTuft', 'Shoulder grass', (rng.uniform(-1820, 1820), rng.uniform(865, 1020), 0),
                'Footpath', (scale, scale, scale))
    for x in range(-2380, 2770, 410):
        scatter('Scree', 'Talus', (x, rng.uniform(1260, 1660), -586),
                'Cliffs', (rng.uniform(.8, 1.42), 1.35, 1.1))

    for x, y, scale in (
        (-1690, -810, .59), (-1560, -1420, .90), (-1020, -1530, .75),
        (-540, -1640, .80), (155, -1605, .82), (745, -1610, .83),
        (1290, -1550, .90), (1770, -1240, .81), (1750, -500, .64),
    ):
        scatter('WoodEdgeSparse', 'Trees on the shoulder', (x, y, -8), 'Woodland', (scale, scale, scale))
    for row, y in enumerate((-2560, -3490, -4380, -5680, -7170, -9100, -11200, -14100)):
        for x in range(-7400 - row * 270, 7350 + row * 270, 825 + row * 53):
            scale = rng.uniform(1.12, 1.68) + row * .07
            scatter('WoodEdgeDense' if rng.random() < .75 else 'WoodEdgeSparse', 'Woodland edge',
                    (x + row % 2 * 390 + rng.uniform(-172, 172), y + rng.uniform(-185, 140), -593),
                    'Woodland', (scale, scale, scale))
    for x, y, yaw, scale in (
        (-4660, -6480, -13, (2.6, 2.8, 1.9)), (1900, -8020, 13, (2.8, 3.2, 2.8)),
        (8240, -9250, -19, (3.4, 3.8, 3.3)), (-9500, -10000, 13, (3.8, 3.4, 2.5)),
    ):
        scatter('Ridge' if x < 0 else 'Saddle', 'Distant slope', (x, y, -590), 'Woodland', scale, yaw)


def light_and_save(world):
    sun = spawn(ue.DirectionalLight, 'Afternoon sun', (0, 0, 3200), ue.Rotator(pitch=-38, yaw=-62))
    light = sun.get_component_by_class(ue.DirectionalLightComponent)
    light.set_editor_property('mobility', ue.ComponentMobility.MOVABLE)
    light.set_editor_property('intensity', 2.8)
    light.set_editor_property('use_temperature', True)
    light.set_editor_property('temperature', 6800)
    sky = spawn(ue.SkyLight, 'Sky fill', (0, 0, 2000))
    fill = sky.get_component_by_class(ue.SkyLightComponent)
    fill.set_editor_property('mobility', ue.ComponentMobility.MOVABLE)
    fill.set_editor_property('source_type', ue.SkyLightSourceType.SLS_SPECIFIED_CUBEMAP)
    fill.set_editor_property('cubemap', load('/Engine/MapTemplates/Sky/DaylightAmbientCubemap'))
    fill.set_editor_property('intensity', .95)
    spawn(ue.SkyAtmosphere, 'Sky', (0, 0, 0))

    eye = (2250, 6200, 3100)
    rotation = ue.MathLibrary.find_look_at_rotation(ue.Vector(*eye), ue.Vector(-30, -80, 837))
    camera = spawn(ue.CameraActor, 'Fortress overview', eye, rotation)
    camera.set_editor_property('auto_activate_for_player', ue.AutoReceiveInput.PLAYER0)
    component = camera.get_component_by_class(ue.CameraComponent)
    component.set_field_of_view(45.5)
    exposure = component.get_editor_property('post_process_settings')
    exposure.set_editor_property('override_auto_exposure_bias', True)
    exposure.set_editor_property('auto_exposure_bias', -.25)
    component.set_editor_property('post_process_settings', exposure)
    spawn(ue.PlayerStart, 'Review start', eye, rotation)
    ue.get_editor_subsystem(ue.UnrealEditorSubsystem).set_level_viewport_camera_info(ue.Vector(*eye), rotation)
    if not ue.EditorLoadingAndSavingUtils.save_map(world, PLUGIN + '/Maps/OberstadtTowers'):
        raise RuntimeError('Could not save the Oberstadt Towers level')


def showcase(meshes):
    world = ue.EditorLoadingAndSavingUtils.new_blank_map(False)
    if not world:
        raise RuntimeError('Could not create the Oberstadt Towers level')

    for index, (x, y, yaw) in enumerate(((250, -250, 0), (250, 250, 90),
                                        (-250, 250, 180), (-250, -250, 270)), 1):
        place(meshes['FortKeepQuarter'], f'Keep quarter {index}', (-1100 + x, 200 + y, 0),
              'Fortress/Assembled keep', yaw)
    place(meshes['FortKeep2x2'], 'One-piece keep, sunk 960 cm', (900, 350, -960), 'Fortress/One-piece keep')
    place(meshes['FortRoundBlind'], 'Blind round tower at grade', (-250, -970, 0), 'Fortress/Round towers')
    place(meshes['FortRoundBlind'], 'Blind round tower, sunk 480 cm', (1080, -935, -480), 'Fortress/Round towers')

    walls()
    landscape()
    light_and_save(world)


if __name__ == '__main__':
    showcase(install_meshes())
    print('TOWER_INSTALL_OK', DESTINATION, PLUGIN + '/Maps/OberstadtTowers')
