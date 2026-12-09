"""Prepare the authored CastleTown as the Daykan streaming level.

Stage the donor CastleTown.umap and its Art packages at the original mount paths.
Run UnrealEditor-Cmd with -run=pythonscript -script=<this file>. The script saves
only DaykanScenery.umap. After removing the staged donor map and archer idle
animation, run with -VerifyDaykanScenery to check the saved package.
"""

from collections import Counter

import unreal as u


FOLDER = '/BattleScenery/Maps/CastleTown'
DONOR = FOLDER + '/CastleTown'
DAYKAN = FOLDER + '/DaykanScenery'
GARRISON_TAGS = {'CastleTownGarrison', 'CastleTownGarrisonBow'}
LIGHTING_CLASSES = (u.DirectionalLight, u.SkyLight, u.SkyAtmosphere, u.ExponentialHeightFog)
CITADEL_GAMEPLAY_LABELS = {
    'FortGatehouse', 'FortStairStone', 'FortWallHigh', 'Gate pier collision',
    'RoofTurret', 'TowerRoundHigh', 'WallBartizan',
}


def classification(actor):
    group = str(actor.get_folder_path())
    if group == 'Garrison' or GARRISON_TAGS.intersection(map(str, actor.tags)):
        return 'garrison'
    if isinstance(actor, (u.PlayerStart, *LIGHTING_CLASSES)):
        return 'standalone setup'
    if group == 'Citadel' and actor.get_actor_label() in CITADEL_GAMEPLAY_LABELS:
        return 'runtime citadel'
    return 'scenery'


def mesh_name(actor):
    mesh = None
    if isinstance(actor, u.StaticMeshActor):
        mesh = actor.static_mesh_component.static_mesh
    elif isinstance(actor, u.SkeletalMeshActor):
        mesh = actor.skeletal_mesh_component.skeletal_mesh_asset
    assert mesh or not isinstance(actor, (u.StaticMeshActor, u.SkeletalMeshActor)), actor.get_actor_label()
    return mesh.get_name() if mesh else ''


def signature(actor):
    return (
        actor.get_actor_label(), str(actor.get_folder_path()), actor.get_class().get_name(),
        mesh_name(actor), str(actor.get_actor_transform()),
    )


def verify_actors(actors):
    assert Counter(map(classification, actors)) == {'scenery': 327}
    meshes = Counter(map(mesh_name, actors))
    expected_counts = {
        'KeepGabled': 1, 'TownGround': 1, 'CastlePennon': 4, 'MarketBooth': 4,
        'Church': 1, 'Windmill': 1, 'Farmhouse': 18, 'Barn': 3,
        'TowerRound': 6, 'FortTowerStraight': 10, 'FortStairWood': 3, 'FortGatehouse': 2,
    }
    for name, count in expected_counts.items():
        assert meshes[name] == count, (name, meshes[name])

    gates = [actor for actor in actors if mesh_name(actor) == 'FortGatehouse']
    locations = {(actor.get_actor_location().x, actor.get_actor_location().y) for actor in gates}
    assert locations == {(-2000, 5000), (6500, 3000)}, locations
    for gate in gates:
        assert str(gate.get_folder_path()) == 'Outer curtain'
        comp = gate.skeletal_mesh_component
        anim = comp.get_editor_property('animation_data')
        assert anim.anim_to_play.get_name() == 'GateOpen'
        assert not anim.get_editor_property('saved_playing')
        assert not anim.get_editor_property('saved_looping')
        assert abs(anim.get_editor_property('saved_position') - anim.anim_to_play.get_play_length()) < .01
        assert comp.get_collision_enabled() == u.CollisionEnabled.NO_COLLISION

    jambs = [actor for actor in actors if actor.get_actor_label() == 'Gate pier collision']
    assert len(jambs) == 4
    assert all(str(actor.get_folder_path()) == 'Outer curtain' for actor in jambs)
    u.log(f'DAYKAN_SCENERY_ACTORS_OK {len(actors)} actors, 2 open outer gates, 4 jambs')


def prepare(actor_system):
    assets = u.EditorAssetLibrary
    assert not assets.does_asset_exist(DAYKAN), f'{DAYKAN} already exists'
    world = u.EditorLoadingAndSavingUtils.load_map(DONOR)
    assert world, DONOR
    actors = actor_system.get_all_level_actors()
    counts = Counter(map(classification, actors))
    assert counts == {'garrison': 16, 'standalone setup': 5, 'runtime citadel': 43, 'scenery': 327}, counts
    retained = [actor for actor in actors if classification(actor) == 'scenery']
    expected = Counter(map(signature, retained))
    for kind in ('garrison', 'standalone setup', 'runtime citadel'):
        for actor in actors:
            if classification(actor) == kind:
                assert actor_system.destroy_actor(actor), actor.get_actor_label()
        actors = actor_system.get_all_level_actors()
    current = actor_system.get_all_level_actors()
    assert Counter(map(signature, current)) == expected
    verify_actors(current)
    world.get_world_settings().set_editor_property('default_game_mode', None)
    assert u.EditorLoadingAndSavingUtils.save_map(world, DAYKAN), DAYKAN
    u.log('DAYKAN_SCENERY_SAVED ' + DAYKAN)


def verify(actor_system):
    world = u.EditorLoadingAndSavingUtils.load_map(DAYKAN)
    assert world, DAYKAN
    verify_actors(actor_system.get_all_level_actors())
    assert not world.get_world_settings().get_editor_property('default_game_mode')
    registry = u.AssetRegistryHelpers.get_asset_registry()
    registry.scan_paths_synchronous([FOLDER], True)
    options = u.AssetRegistryDependencyOptions(
        include_soft_package_references=True, include_hard_package_references=True,
        include_searchable_names=False, include_soft_management_references=False,
        include_hard_management_references=False,
    )
    dependencies = set(map(str, registry.get_dependencies(DAYKAN, options)))
    assert DONOR not in dependencies
    assert not any('A_CastleTownArcherIdle' in package or 'Mercenary_Archer' in package
                   for package in dependencies)
    for name, base in [('FortWallHigh', 'AntiqueFortress'), ('TowerRoundHigh', 'RoyalCastle'),
                       ('TowerRound', 'RoyalCastle'), ('FortStairStone', 'AntiqueFortress')]:
        mesh = u.load_asset(f'/BattleScenery/Meshes/{base}/{name}')
        assert mesh, name
        u.log(f'DAYKAN_SCENERY_MESH_BOUNDS {name} {mesh.get_bounds()}')
    u.log('DAYKAN_SCENERY_RELOAD_OK ' + DAYKAN)

    host = u.EditorLoadingAndSavingUtils.new_blank_map(False)
    streamed_level = u.EditorLevelUtils.add_level_to_world(host, DAYKAN, u.LevelStreamingDynamic)
    assert streamed_level and streamed_level.get_loaded_level(), DAYKAN
    verify_actors(actor_system.get_all_level_actors())
    u.log('DAYKAN_SCENERY_STREAMING_OK ' + DAYKAN)


actors = u.get_editor_subsystem(u.EditorActorSubsystem)
if '-verifydaykanscenery' in u.SystemLibrary.get_command_line().lower().split():
    verify(actors)
else:
    prepare(actors)
