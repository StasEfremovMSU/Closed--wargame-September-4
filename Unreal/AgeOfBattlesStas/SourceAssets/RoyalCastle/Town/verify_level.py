"""Reload the saved map and check its saved layout and gate settings."""
import unreal as u
world=u.EditorLoadingAndSavingUtils.load_map('/BattleScenery/Maps/CastleTown/CastleTown')
assert world
actors=u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
by_mesh={}
for a in actors:
    if isinstance(a,u.StaticMeshActor) and a.static_mesh_component.static_mesh:
        by_mesh.setdefault(a.static_mesh_component.static_mesh.get_name(),[]).append(a)
def positions(items):
    return {(round(a.get_actor_location().x/100),round(-a.get_actor_location().y/100)) for a in items}
assert positions(by_mesh['TowerRound'])=={(-65,-50),(65,-50),(65,-5),(15,-5),(15,55),(-65,55)}
assert positions(by_mesh['TowerRoundHigh'])=={(-45,-5),(0,-5),(0,30),(-45,30)}
assert len(by_mesh['FortTowerStraight'])==10 and len(by_mesh['KeepGabled'])==1
assert len(by_mesh['WallBartizan'])==5 and len(by_mesh['RoofTurret'])==3
gates=[a for a in actors if isinstance(a,u.SkeletalMeshActor)]
assert positions(gates)=={(-20,-50),(65,-30),(-20,-5)}
for a in gates:
    anim=a.skeletal_mesh_component.get_editor_property('animation_data')
    assert anim.anim_to_play.get_name()=='GateOpen' and not anim.get_editor_property('saved_playing')
    assert abs(anim.get_editor_property('saved_position')-anim.anim_to_play.get_play_length())<.01
assert len(by_mesh['Farmhouse'])+len(by_mesh['Barn'])>=18
assert len(by_mesh['Farmhouse'])+len(by_mesh['Barn'])==sum(len(by_mesh[n]) for n in ('RoofTile','RoofHipped','RoofSlate'))
assert len(by_mesh['MarketBooth'])==4 and len(by_mesh['Church'])==1
assert all(s.material_interface and 'WorldGridMaterial' not in s.material_interface.get_name()
           for n in ('KeepGabled','TownGround','MarketBooth','CastlePennon','FortWallHigh','Farmhouse')
           for s in by_mesh[n][0].static_mesh_component.static_mesh.static_materials)
u.log('CASTLE_TOWN_CHECK_OK '+str({n:len(by_mesh[n]) for n in ('FortWall','FortWallHigh','FortTowerStraight','TowerRound','TowerRoundHigh','Farmhouse','Barn')}))
