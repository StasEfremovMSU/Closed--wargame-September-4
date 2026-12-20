"""Run in a fresh Unreal Python commandlet to check the saved bridge kit and map."""
import math

import unreal as ue


BASE = '/BattleScenery/Meshes/AntiqueFortress'
MAP = '/BattleScenery/Maps/OberstadtBridges'
MODULES = {
    'FortGateBridgeSpan': (500, None, {'Cedar', 'Iron'}),
    'FortGateBridgeBank': (250, None, {'Cedar', 'Iron'}),
    'FortGateBridgeTrestle': (None, None, {'Cedar', 'Iron'}),
    'FortWalkBridgeHigh': (500, 170, {'Ashlar', 'Limestone', 'Paving'}),
}


def load(name):
    result = ue.load_asset(BASE + '/' + name)
    assert result, name
    return result


def near(value, expected, tolerance=1.0):
    return abs(value - expected) <= tolerance


def check_assets():
    ue.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous(['/BattleScenery'], True)
    missing = [BASE + '/' + name for name in MODULES
               if not ue.EditorAssetLibrary.does_asset_exist(BASE + '/' + name)]
    if not ue.EditorAssetLibrary.does_asset_exist(MAP):
        missing.append(MAP)
    assert not missing, f'Bridge assets missing from disk: {missing}'
    meshes = {}
    for name, (length, width, materials) in MODULES.items():
        mesh = load(name)
        box = mesh.get_bounding_box()
        if length:
            assert near(box.min.x, -length / 2) and near(box.max.x, length / 2), (name, box)
        if width:
            assert near(box.min.y, -width / 2) and near(box.max.y, width / 2), (name, box)
        assert mesh.get_num_tex_coords(0) > 0 and mesh.get_num_triangles(0) > 0, name
        assert mesh.get_editor_property('body_setup').get_editor_property('collision_trace_flag') == (
            ue.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE), name
        slot_names = {str(slot.get_editor_property('imported_material_slot_name')) for slot in mesh.static_materials}
        assert slot_names == materials, (name, slot_names)
        for slot in mesh.static_materials:
            assert slot.material_interface == load('Materials/M_Fort' + str(slot.get_editor_property('imported_material_slot_name'))), name
        meshes[name] = mesh
    return meshes


def check_gate(world, actors):
    gate = next(actor for actor in actors if isinstance(actor, ue.SkeletalMeshActor))
    assert near(gate.get_actor_location().length(), 0, .05) and near(gate.get_actor_rotation().yaw, 0, .05)
    component = gate.skeletal_mesh_component
    gate_mesh = load('FortGatehouse')
    assert component.get_editor_property('skeletal_mesh_asset') == gate_mesh
    cycle = load('GateCycle')
    assert cycle.get_editor_property('skeleton') == gate_mesh.skeleton
    assert near(cycle.get_play_length(), 151 / 24, .06)
    data = component.get_editor_property('animation_data')
    assert component.get_editor_property('animation_mode') == ue.AnimationMode.ANIMATION_SINGLE_NODE
    assert data.anim_to_play == cycle and data.saved_looping and data.saved_playing
    assert near(data.saved_position, 2.85, .01)
    closed, opened, again = [ue.AnimationLibrary.get_bone_pose_for_time(cycle, 'Bridge', seconds, False)
                              for seconds in (0, 3.0, 151 / 24)]

    def angle(first, second):
        dot = abs(sum(getattr(first.rotation, key) * getattr(second.rotation, key) for key in ('x', 'y', 'z', 'w')))
        return math.degrees(2 * math.acos(min(1, dot)))

    assert near(angle(closed, opened), 90, 2) and near(angle(closed, again), 0, 1)
    leaf = next(actor for actor in actors if actor.get_actor_label() == 'Drawbridge collision')
    assert leaf.get_attach_parent_actor() == gate
    assert str(leaf.static_mesh_component.get_attach_socket_name()) == 'Bridge'
    for x in (-125, 0, 125):
        for y in (286, 460, 633):
            surface(world, actors, leaf, x, y, 27)
    for x in (-98, 0, 98):
        clear_walk(world, (x, 200, 115), (x, 700, 115))


def trace(world, start, end, ignore):
    return ue.SystemLibrary.line_trace_single(
        world, ue.Vector(*start), ue.Vector(*end), ue.TraceTypeQuery.ECC_VISIBILITY,
        True, ignore, ue.DrawDebugTrace.NONE, True)


def clear_walk(world, start, end):
    for first, last in ((start, end), (end, start)):
        hit = ue.SystemLibrary.capsule_trace_single(
            world, ue.Vector(*first), ue.Vector(*last), 32, 82,
            ue.TraceTypeQuery.ECC_VISIBILITY, True, [], ue.DrawDebugTrace.NONE, False)
        assert not hit, ('Walk blocked', first, last, hit)


def surface(world, actors, actor, x, y, z, tolerance=1.0):
    hit = trace(world, (x, y, z + 15), (x, y, z - 15), [other for other in actors if other != actor])
    assert hit and near(hit.to_tuple()[5].z, z, tolerance), (actor.get_actor_label(), x, y, z, hit)
    assert hit.to_tuple()[7].z > .95, (actor.get_actor_label(), x, y, z, hit.to_tuple())


def check_map(meshes):
    # Make the pre-existing collision meshes ready before the world builds its queries.
    tower = load('FortTowerHighEnd')
    for mesh in (tower, ue.load_asset('/Engine/BasicShapes/Cube'), ue.load_asset('/BattleScenery/Meshes/ReviewGround')):
        assert mesh.get_num_triangles(0) > 0
    world = ue.EditorLoadingAndSavingUtils.load_map(MAP)
    assert world, MAP
    actors = ue.get_editor_subsystem(ue.EditorActorSubsystem).get_all_level_actors()
    static = [actor for actor in actors if isinstance(actor, ue.StaticMeshActor)]
    expected = (
        ('FortGateBridgeSpan', (0, 888, 27), 90),
        ('FortGateBridgeBank', (0, 1263, 27), 90),
        ('FortGateBridgeTrestle', (0, 748, 27), 90),
        ('FortGateBridgeTrestle', (0, 1028, 27), 90),
        ('FortWalkBridgeHigh', (-1300, 0, 0), 0),
        ('FortTowerHighEnd', (-1800, 0, 0), 0),
        ('FortTowerHighEnd', (-800, 0, 0), 180),
    )
    installed = []
    for name, position, yaw in expected:
        mesh = meshes.get(name) or load(name)
        matches = [actor for actor in static if actor.static_mesh_component.static_mesh == mesh
                   and near((actor.get_actor_location() - ue.Vector(*position)).length(), 0, .05)]
        assert len(matches) == 1, (name, position)
        actor = matches[0]
        assert near((actor.get_actor_rotation().yaw - yaw + 180) % 360, 180, .05), (name, yaw)
        assert near((actor.get_actor_scale3d() - ue.Vector(1, 1, 1)).length(), 0, .05), name
        installed.append(actor)
    span, bank, first_trestle, second_trestle, high, west_tower, east_tower = installed
    assert span.static_mesh_component.static_mesh.get_bounding_box().max.y >= 139
    for x in (-125, 0, 125):
        for y in (643, 871, 1131):
            surface(world, actors, span, x, y, 27)
    for y, z in ((1146, 26), (1254, 12), (1380, -4)):
        surface(world, actors, bank, 0, y, z, 2.0)
    for trestle in (first_trestle, second_trestle):
        bounds = trestle.static_mesh_component.static_mesh.get_bounding_box()
        assert near(bounds.max.z, -51) and -415 < bounds.min.z < -405, bounds
        surface(world, actors, trestle, 0, trestle.get_actor_location().y, -24)
    for x in (-1547, -1300, -1053):
        surface(world, actors, high, x, 0, 720)
    for tower, x in ((west_tower, -1560), (east_tower, -1040)):
        surface(world, actors, tower, x, 0, 720)
    assert not trace(world, (-1640, 0, 814), (-960, 0, 814),
                     [actor for actor in actors if actor not in (high, west_tower, east_tower)]), 'High landing doorways blocked'
    assert not trace(world, (-1300, -130, 400), (-1300, 130, 400),
                     [actor for actor in actors if actor != high]), 'Masonry arch blocked'
    for x in (-125, 0, 125):
        assert not trace(world, (x, 640, 105), (x, 1387, 105), []), ('Timber crossing obstructed', x)
    landing = trace(world, (0, 1400, 20), (0, 1400, -20), [])
    assert landing and near(landing.to_tuple()[5].z, 0), ('Ramp does not meet the far bank', landing)
    ravine = trace(world, (330, 700, 20), (330, 700, -460), [])
    assert ravine and ravine.to_tuple()[5].z < -250, ('Ravine filled across the bridge', ravine)
    for x in (-98, 0, 98):
        clear_walk(world, (x, 640, 115), (x, 1138, 115))
        clear_walk(world, (x, 1138, 115), (x, 1400, 95))
    clear_walk(world, (-1640, 0, 808), (-960, 0, 808))
    check_gate(world, actors)
    print('BRIDGE_RELOAD_OK', 'four meshes, two landings, two supports, two high tower doors, open arch, gate cycle')


if __name__ == '__main__':
    check_map(check_assets())
