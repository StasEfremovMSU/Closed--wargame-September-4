"""Open and save the kit assembly level, rechecking the imported meshes in a fresh editor."""
from pathlib import Path
import importlib.util
import sys
import unreal as ue
root=Path(__file__).resolve().parents[1]
common=root.parent/'AntiqueFortress'/'Source'
sys.path.insert(0,str(common))
spec=importlib.util.spec_from_file_location('antique_import',common/'import_unreal.py')
kit=importlib.util.module_from_spec(spec);spec.loader.exec_module(kit)
world=ue.EditorLoadingAndSavingUtils.new_blank_map(False)
folder='/BattleScenery/Meshes/RoyalCastle/'
meshes={}
for file in (root/'Models').glob('*.fbx'):
    m=ue.load_asset(folder+file.stem)
    assert m,file
    for slot in m.static_materials:
        label=str(slot.get_editor_property('imported_material_slot_name'))
        path=(folder+'Materials/M_'+label if label in ('Clay','Slate','Shadow','Glass')
              else kit.BASE+'/Materials/M_Fort'+label)
        assert slot.material_interface==ue.load_asset(path),(file,label,path)
    assert m.get_editor_property('body_setup').get_editor_property('collision_trace_flag')==ue.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE
    meshes[file.stem]=m
assert len(meshes)==11
def place(name,x,y,z=0,yaw=0):
    mesh=meshes.get(name) or ue.load_asset(kit.BASE+'/'+name)
    assert mesh,name
    actor=kit.spawn(ue.StaticMeshActor,name,(x*100,-y*100,z*100),ue.Rotator(yaw=-yaw))
    actor.static_mesh_component.set_static_mesh(mesh)
place('KeepGabled',-17,7);place('KeepTerraceBase',4,7);place('KeepUpperTower',-1,9.5,7.58)
place('TowerRoundHigh',19,-2);place('RoofTurret',19,-2,13.92)
place('FortWallHigh',14,-2);place('WallBartizan',14,-2.8,7.2)
place('FortWallHigh',19,3,0,90)
place('TowerRound',-17,-9);place('RoofTurret',-17,-9,11.52)
for x in (-2.5,2.5):place('BridgeArch',x,-8)
for x in (-5,0,5):place('BridgePier',x,-8)
place('BridgeRamp',-7.5,-8);place('BridgeRamp',7.5,-8,0,180)
kit.finish_level(world,'RoyalCastleModules',ue.Vector(3300,6500,4100),ue.Vector(0,0,590))
ue.log('ROYAL_RELOAD_OK 11 meshes; showcase saved')
