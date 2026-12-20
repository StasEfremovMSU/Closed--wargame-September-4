"""Exercise the tower kit and its saved demonstration level in a fresh UE process."""
import math

import unreal as ue


ROOT = '/BattleScenery'
TOWERS = ROOT + '/Meshes/Oberstadt'
MAP = ROOT + '/Maps/OberstadtTowers'
MODULES = {
    'FortKeepQuarter': ((-250, -293, 0), (293, 250, 1823.5), {'Ashlar', 'Limestone', 'Paving'}),
    'FortKeep2x2': ((-543, -543, 0), (543, 543, 1823.5), {'Ashlar', 'Limestone', 'Paving'}),
    'FortRoundBlind': ((-300, -300, 0), (300, 300, 2165),
                       {'Ashlar', 'Limestone', 'Paving', 'Cedar', 'Iron', 'Slate'}),
}
SOCKETS = (
    (91.11, 125.40, 54), (-91.11, 125.40, 126),
    (-91.11, -125.40, -126), (91.11, -125.40, -54),
)


def close_vector(actual, expected, tolerance=.15):
    return (actual - ue.Vector(*expected)).length() <= tolerance


def close_yaw(actual, expected):
    return abs((actual - expected + 180) % 360 - 180) < .02


def check_assets():
    ue.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous([ROOT], True)
    paths = [TOWERS + '/' + name for name in MODULES] + [MAP]
    missing = [path for path in paths if not ue.EditorAssetLibrary.does_asset_exist(path)]
    assert not missing, f'Tower content missing from disk: {missing}'

    meshes = {}
    for name, (minimum, maximum, expected_slots) in MODULES.items():
        mesh = ue.load_asset(TOWERS + '/' + name)
        bounds = mesh.get_bounding_box()
        assert close_vector(bounds.min, minimum) and close_vector(bounds.max, maximum), (name, bounds)
        assert mesh.get_num_tex_coords(0) > 0 and mesh.get_num_triangles(0) > 0, name
        collision = mesh.get_editor_property('body_setup').get_editor_property('collision_trace_flag')
        assert collision == ue.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE, (name, collision)
        actual_slots = {str(slot.get_editor_property('imported_material_slot_name')): slot.material_interface
                        for slot in mesh.static_materials}
        assert len(mesh.static_materials) == len(expected_slots) and set(actual_slots) == expected_slots, name
        for label, material in actual_slots.items():
            path = ('RoyalCastle/Materials/M_Slate' if label == 'Slate'
                    else 'AntiqueFortress/Materials/M_Fort' + label)
            path = ROOT + '/Meshes/' + path
            expected_material = ue.load_asset(path)
            assert expected_material is not None, f'Missing expected material {path}'
            assert material == expected_material, (name, label, material)
        meshes[name] = mesh

    round_tower = meshes['FortRoundBlind']
    for index, (x, y, yaw) in enumerate(SOCKETS, 1):
        socket = round_tower.find_socket(f'Soldier{index:02}')
        assert socket, f'Missing gallery socket Soldier{index:02}'
        assert close_vector(socket.relative_location, (x, y, 1700)), socket.relative_location
        assert close_yaw(socket.relative_rotation.yaw, yaw), socket.relative_rotation
        assert close_vector(socket.relative_scale, (1, 1, 1)), socket.relative_scale
    return meshes


def trace(world, start, end, ignore, capsule=None):
    args = (world, ue.Vector(*start), ue.Vector(*end))
    query = (ue.TraceTypeQuery.ECC_VISIBILITY, False, ignore, ue.DrawDebugTrace.NONE, False)
    if capsule:
        return ue.SystemLibrary.capsule_trace_single(*args, *capsule, *query)
    return ue.SystemLibrary.line_trace_single(*args, *query)


def check_deck(world, actors, tower, x, y, deck):
    ignore = [actor for actor in actors if actor not in tower]
    # Cross the quarter boundaries in both directions with a pawn-sized capsule.
    # Keep other scene actors in these sweeps to also detect misplaced scenery.
    for cross in (-340, -125, 0, 125, 340):
        z = deck + 92
        segments = [
            ((x - 400, y + cross, z), (x + 400, y + cross, z)),
            ((x + cross, y - 400, z), (x + cross, y + 400, z)),
        ]
        for start, end in segments:
            for first, last in ((start, end), (end, start)):
                assert not trace(world, first, last, [], capsule=(34, 88)), ('Keep deck blocked', first, last)

    for dx in (-390, -1, 0, 1, 390):
        for dy in (-390, -1, 0, 1, 390):
            point = (x + dx, y + dy, deck)
            hit = trace(world, (point[0], point[1], deck + 20), (point[0], point[1], deck - 15), ignore)
            assert hit, ('Keep deck gap', point)
            fields = hit.to_tuple()
            assert close_vector(fields[5], point, .5) and fields[7].z > .95, ('Uneven keep deck', point, hit)


def check_round(world, actors, tower, x, y, offset):
    ignore = [actor for actor in actors if actor != tower]
    component = tower.static_mesh_component
    assert {str(name) for name in component.get_all_socket_names()} == {
        f'Soldier{index:02}' for index in range(1, 5)
    }
    # Sample where old entrances and embrasures would be, including just above
    # the foot and below the projecting upper rings. Trace inward from outdoors.
    for height in (18, 110, 340, 525, 735, 970, 1190, 1400, 1560):
        for index in range(60):
            angle = index * math.tau / 60
            dx, dy = math.cos(angle), math.sin(angle)
            z = offset + height
            hit = trace(world, (x + dx * 280, y + dy * 280, z), (x + dx * 230, y + dy * 230, z), ignore)
            assert hit, ('Round shaft opening', tower.get_actor_label(), height, index * 6)
            point = hit.to_tuple()[5]
            assert abs(math.hypot(point.x - x, point.y - y) - 240) < 3, ('Round shaft radius', point)

    # Ten gallery openings alternate with piers. Check both kinds of sector.
    for index in range(20):
        angle = index * math.tau / 20
        dx, dy = math.cos(angle), math.sin(angle)
        z = offset + 1880
        hit = trace(world, (x + dx * 295, y + dy * 295, z), (x + dx * 190, y + dy * 190, z), ignore)
        assert bool(hit) == (index % 2 == 0), ('Gallery opening or pier', tower.get_actor_label(), index)

    for sx, sy, yaw in SOCKETS:
        floor = offset + 1700
        hit = trace(world, (x + sx, y + sy, floor + 12), (x + sx, y + sy, floor - 12), ignore)
        assert hit and abs(hit.to_tuple()[5].z - floor) < .5, ('Gallery floor', tower.get_actor_label(), yaw)


def check_map(meshes):
    world = ue.EditorLoadingAndSavingUtils.load_map(MAP)
    assert world, MAP
    actors = ue.get_editor_subsystem(ue.EditorActorSubsystem).get_all_level_actors()
    static = [actor for actor in actors if isinstance(actor, ue.StaticMeshActor)]
    expected = [
        ('FortKeepQuarter', (-850, -50, 0), 0),
        ('FortKeepQuarter', (-850, 450, 0), 90),
        ('FortKeepQuarter', (-1350, 450, 0), 180),
        ('FortKeepQuarter', (-1350, -50, 0), 270),
        ('FortKeep2x2', (900, 350, -960), 0),
        ('FortRoundBlind', (-250, -970, 0), 0),
        ('FortRoundBlind', (1080, -935, -480), 0),
    ]
    installed = []
    for name, position, yaw in expected:
        matches = [actor for actor in static if actor.static_mesh_component.static_mesh == meshes[name]
                   and close_vector(actor.get_actor_location(), position)]
        assert len(matches) == 1, (name, position, matches)
        actor = matches[0]
        assert close_yaw(actor.get_actor_rotation().yaw, yaw), (name, yaw)
        assert close_vector(actor.get_actor_scale3d(), (1, 1, 1)), name
        installed.append(actor)
    quarters = installed[:4]
    assert {str(actor.get_folder_path()) for actor in quarters} == {'Fortress/Assembled keep'}
    assert len([actor for actor in static if actor.static_mesh_component.static_mesh in meshes.values()]) == 7
    check_deck(world, actors, quarters, -1100, 200, 1718)
    check_deck(world, actors, installed[4:5], 900, 350, 758)
    check_round(world, actors, installed[5], -250, -970, 0)
    check_round(world, actors, installed[6], 1080, -935, -480)
    assert any(actor.static_mesh_component.static_mesh.get_name() == 'FortWall' for actor in static
               if actor.static_mesh_component.static_mesh)
    assert any(actor.static_mesh_component.static_mesh.get_name() == 'CliffLedge' for actor in static
               if actor.static_mesh_component.static_mesh)
    assert any(isinstance(actor, ue.DirectionalLight) for actor in actors)
    cameras = [actor for actor in actors if isinstance(actor, ue.CameraActor)]
    assert len(cameras) == 1
    assert cameras[0].get_editor_property('auto_activate_for_player') == ue.AutoReceiveInput.PLAYER0
    print('TOWER_RELOAD_OK', '3 meshes with material bindings, 4 sockets, 7 tower actors, '
          '40 capsule sweeps across both deck axes, 50 deck contacts, 1080 radial shaft traces, 20 gallery openings')


if __name__ == '__main__':
    check_map(check_assets())
