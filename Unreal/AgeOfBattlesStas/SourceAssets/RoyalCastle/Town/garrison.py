"""Bake the standing archer pose for the Castle Town exploration map."""
import math
import unreal as u

MERCENARIES = '/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons/'
BATTLE_MATERIALS = '/Game/Battle/Materials/'
GARRISON_TAG = 'CastleTownGarrison'
IDLE_NAME = 'A_CastleTownArcherIdle'
TOWERS = {(65, -50), (0, 30)}
SOCKETS = tuple(f'Soldier{i:02d}' for i in range(1, 5))
SKIN_TONES = ((236, 188, 159), (215, 161, 124), (193, 143, 106), (161, 112, 76))
UP = u.Vector(0, 0, 1)
DOWN = u.Vector(0, 0, -1)
m = u.MathLibrary


def standing_pose(component):
    """Sample the stationary bowman from RegimentFigureRig at zero gait and attack."""
    bones = [str(component.get_bone_name(i)) for i in range(component.get_num_bones())]
    local = {bone: component.get_ref_pose_transform(i) for i, bone in enumerate(bones)}
    parents = {bone: str(component.get_parent_bone(bone)) for bone in bones}
    rest = {}
    for bone in bones:
        rest[bone] = m.compose_transforms(local[bone], rest.get(parents[bone], u.Transform()))
    forward = rest['toe_L'].translation - rest['foot_L'].translation
    forward = m.normal(u.Vector(forward.x, forward.y, 0))
    right = m.cross_vector_vector(UP, forward)
    directions = {
        'upper_arm_L': ('forearm_L', DOWN - right * .22 + forward * .10),
        'upper_arm_R': ('forearm_R', DOWN + right * .22 + forward * .10),
        'forearm_L': ('hand_L', DOWN * .65 + forward * .60),
        'forearm_R': ('hand_R', DOWN * .65 + forward * .60),
        'thigh_L': ('shin_L', DOWN - right * .05),
        'thigh_R': ('shin_R', DOWN + right * .05),
        'shin_L': ('foot_L', DOWN),
        'shin_R': ('foot_R', DOWN),
    }
    posed = {}
    for bone in bones:
        parent = posed.get(parents[bone], u.Transform())
        joint = m.compose_transforms(local[bone], parent)
        if bone in directions:
            child, direction = directions[bone]
            axis = m.quat_rotate_vector(joint.rotation, m.normal(local[child].translation))
            delta = m.quat_find_between_normals(axis, m.normal(direction))
            joint.rotation = m.quat_normalized(m.multiply_quat_quat(delta, joint.rotation))
            local[bone] = m.make_relative_transform(joint, parent)
        posed[bone] = joint
    contact = ('toe_L', 'toe_R', 'heel_02_L', 'heel_02_R')
    sole_delta = min(rest[n].translation.z for n in contact) - min(posed[n].translation.z for n in contact)
    yaw = math.degrees(math.atan2(forward.y, forward.x))
    bow_up = m.normal(UP - right * .44)
    bow_rotation = m.conv_rotator_to_quaternion(m.make_rot_from_yz(forward * -1, bow_up))
    grip = u.Transform(posed['hand_L'].translation, m.quat_rotator(bow_rotation), u.Vector(.83, .83, .83))
    return {bone: local[bone] for bone in directions}, yaw, sole_delta, grip


def bake_idle(folder, mesh, pose):
    assets = u.EditorAssetLibrary
    object_path = f'{folder}/{IDLE_NAME}'
    sequence = assets.load_asset(object_path) if assets.does_asset_exist(object_path) else None
    if sequence is None:
        factory = u.AnimSequenceFactory()
        factory.set_editor_property('target_skeleton', mesh.get_editor_property('skeleton'))
        factory.set_editor_property('preview_skeletal_mesh', mesh)
        sequence = u.AssetToolsHelpers.get_asset_tools().create_asset(IDLE_NAME, folder, u.AnimSequence, factory)
    assert sequence and sequence.get_skeleton() == mesh.get_editor_property('skeleton')
    controller = sequence.get_editor_property('controller')
    controller.open_bracket('Bake standing archer', False)
    controller.remove_all_bone_tracks(False)
    controller.set_frame_rate(u.FrameRate(30, 1), False)
    controller.set_number_of_frames(u.FrameNumber(1), False)
    for bone, transform in pose.items():
        assert controller.add_bone_curve(bone, False), bone
        assert controller.set_bone_track_keys(
            bone, [transform.translation] * 2, [transform.rotation] * 2, [transform.scale3d] * 2, False
        ), bone
    controller.close_bracket(False)
    assert sequence.get_play_length() > 0
    return sequence


def set_idle(component, sequence):
    component.set_animation_mode(u.AnimationMode.ANIMATION_SINGLE_NODE)
    animation = component.get_editor_property('animation_data')
    animation.anim_to_play = sequence
    animation.set_editor_property('saved_position', 0.0)
    animation.set_editor_property('saved_playing', False)
    animation.set_editor_property('saved_looping', False)
    component.set_editor_property('animation_data', animation)
    component.set_collision_enabled(u.CollisionEnabled.NO_COLLISION)
    component.set_update_animation_in_editor(True)
    component.set_animation(sequence)


def attach(actor, parent, socket, transform):
    snap = u.AttachmentRule.SNAP_TO_TARGET
    assert actor.attach_to_component(parent, socket, snap, snap, snap, False)
    actor.set_actor_relative_transform(transform, False, True)


def add_garrison(folder):
    """Populate two demonstration towers via their four authored floor sockets."""
    actor_system = u.get_editor_subsystem(u.EditorActorSubsystem)
    bow_tag = 'CastleTownGarrisonBow'
    actors = actor_system.get_all_level_actors()
    towers = {}
    for actor in actors:
        if isinstance(actor, u.StaticMeshActor):
            mesh = actor.static_mesh_component.static_mesh
            pos = actor.get_actor_location()
            point = (round(pos.x / 100), round(-pos.y / 100))
            if point in TOWERS and mesh and mesh.get_name() in ('TowerRound', 'TowerRoundHigh'):
                towers[point] = actor
    assert set(towers) == TOWERS
    for actor in towers.values():
        assert all(actor.static_mesh_component.does_socket_exist(socket) for socket in SOCKETS)

    for actor in actors:
        if {str(tag) for tag in actor.tags} & {GARRISON_TAG, bow_tag}:
            assert actor_system.destroy_actor(actor)

    archer = u.load_asset(MERCENARIES + 'Mercenary_Archer')
    bow = u.load_asset(MERCENARIES + 'Mercenary_Bow')
    attire = u.load_asset(BATTLE_MATERIALS + 'MI_RegimentFigureBlue')
    bow_material = u.load_asset(BATTLE_MATERIALS + 'MI_RegimentWeapon')
    assert archer and bow and attire and bow_material
    bounds = archer.get_bounds()
    scale = 165.0 / (2 * bounds.box_extent.z)
    sequence = None
    for point in sorted(towers):
        tower = towers[point].static_mesh_component
        for index, socket in enumerate(SOCKETS):
            soldier = actor_system.spawn_actor_from_class(u.SkeletalMeshActor, tower.get_socket_location(socket))
            soldier.tags = [GARRISON_TAG, socket]
            soldier.set_actor_label(f'{tower.static_mesh.get_name()} archer {socket}')
            soldier.set_folder_path('Garrison')
            comp = soldier.skeletal_mesh_component
            comp.set_skeletal_mesh_asset(archer)
            comp.set_material(0, attire)
            # Use the same skin, cloth and leather inputs as the battle renderer.
            red, green, blue = SKIN_TONES[index]
            skin = m.conv_color_to_linear_color(u.Color(r=red, g=green, b=blue, a=255))
            comp.set_default_custom_primitive_data_vector4(0, u.Vector4(skin.r, skin.g, skin.b, 1))
            comp.set_default_custom_primitive_data_vector4(4, u.Vector4(.94 + .04 * index, 1.06 - .04 * index, 0, 0))
            if sequence is None:
                pose, mesh_yaw, sole_delta, grip = standing_pose(comp)
                sequence = bake_idle(folder, archer, pose)
                assert u.EditorAssetLibrary.save_loaded_asset(sequence, False)
                height_offset = (bounds.box_extent.z - bounds.origin.z + sole_delta) * scale
                stance = u.Transform(u.Vector(0, 0, height_offset), u.Rotator(yaw=-mesh_yaw),
                                     u.Vector(scale, scale, scale))
            set_idle(comp, sequence)
            attach(soldier, tower, socket, stance)

            hand_bow = actor_system.spawn_actor_from_class(u.SkeletalMeshActor, soldier.get_actor_location())
            hand_bow.tags = [bow_tag]
            hand_bow.set_actor_label(f'{tower.static_mesh.get_name()} bow {socket}')
            hand_bow.set_folder_path('Garrison')
            bow_comp = hand_bow.skeletal_mesh_component
            bow_comp.set_skeletal_mesh_asset(bow)
            bow_comp.set_material(0, bow_material)
            bow_comp.set_collision_enabled(u.CollisionEnabled.NO_COLLISION)
            attach(hand_bow, comp, '', grip)


if __name__ == '__main__':
    folder = '/BattleScenery/Maps/CastleTown'
    level = folder + '/CastleTown'
    world = u.EditorLoadingAndSavingUtils.load_map(level)
    assert world
    add_garrison(folder + '/Art')
    assert u.EditorLoadingAndSavingUtils.save_map(world, level)
    u.log('CASTLE_TOWN_GARRISON_SAVED')
