"""Rebuild the Castle Town map in the AgeOfBattlesStas Unreal Python commandlet."""
from pathlib import Path
import math,sys,importlib.util
import unreal as u
src=Path(__file__).resolve().parent
sys.path.insert(0,str(src))
from layout import INNER,OUTER,KEEP_GATE,TOWN_GATES,BARTIZANS,LOTS,ring,plantings,height
from garrison import add_garrison
common=src.parents[1]/'AntiqueFortress'/'Source'
sys.path.insert(0,str(common))
spec=importlib.util.spec_from_file_location('fortress_tools',common/'import_unreal.py')
kit=importlib.util.module_from_spec(spec);spec.loader.exec_module(kit)
assets=kit.ASSETS
folder='/BattleScenery/Maps/CastleTown'
local=folder+'/Art'
level=folder+'/CastleTown'
base='/BattleScenery/Meshes'
u.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous(['/BattleScenery'],True)
assets.make_directory(local)
texture=kit.imported(src/'TownGroundColor.jpg',local)
ground=kit.ensure('M_TownGround',local,u.Material,u.MaterialFactoryNew)
edit=u.MaterialEditingLibrary
edit.delete_all_material_expressions(ground)
sample=edit.create_material_expression(ground,u.MaterialExpressionTextureSample,-300,0)
sample.texture=texture
edit.connect_material_property(sample,'RGB',u.MaterialProperty.MP_BASE_COLOR)
rough=edit.create_material_expression(ground,u.MaterialExpressionConstant,-300,160)
rough.r=.93;edit.connect_material_property(rough,'',u.MaterialProperty.MP_ROUGHNESS)
edit.recompile_material(ground);assets.save_loaded_asset(ground,False)
mats={name:u.load_asset(kit.MAT+'/M_Fort'+name) for name in ('Cedar','Limestone','Ochre')}
mats.update(Ground=ground,Timber=u.load_asset('/BattleScenery/Materials/MI_Field_Timber'))
ui=kit.options(u.FBXImportType.FBXIT_STATIC_MESH)
ui.import_mesh=True;ui.import_as_skeletal=False;ui.import_animations=False
ui.static_mesh_import_data.combine_meshes=True
ui.static_mesh_import_data.auto_generate_collision=False
meshes={}
for name in ('TownGround','MarketBooth','CastlePennon'):
    m=kit.imported(src/(name+'.fbx'),local,ui)
    for i,slot in enumerate(m.static_materials):
        label=str(slot.get_editor_property('imported_material_slot_name'))
        m.set_material(i,mats[label]);assert m.get_material(i)==mats[label]
    m.get_editor_property('body_setup').set_editor_property('collision_trace_flag',u.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
    assets.save_loaded_asset(m,False);meshes[name]=m
def mesh(name):
    if name not in meshes:
        if name.startswith('Fort'):collection=kit.BASE
        elif name in ('KeepGabled','TowerRound','TowerRoundHigh','RoofTurret','WallBartizan'):collection=base+'/RoyalCastle'
        else:collection=base
        meshes[name]=u.load_asset(collection+'/'+name)
        assert meshes[name],name
    return meshes[name]
def position(x,y,z=0): return u.Vector(x*100,-y*100,z*100)
def spawn(cls,label,pos,rotation=None):
    return kit.spawn(cls,label,(pos.x,pos.y,pos.z),rotation)
def add(name,x,y,z=0,yaw=0,scale=(1,1,1),group='Town'):
    actor=spawn(u.StaticMeshActor,name,position(x,y,z),u.Rotator(yaw=-yaw))
    actor.static_mesh_component.set_static_mesh(mesh(name))
    actor.set_actor_scale3d(u.Vector(*scale));actor.set_folder_path(group)
    return actor
world=u.EditorLoadingAndSavingUtils.new_blank_map(False)
world.get_world_settings().set_editor_property('default_game_mode',u.GameModeBase)
add('TownGround',0,0,group='Landscape')
gate_mesh=u.load_asset(kit.BASE+'/FortGatehouse')
opening=u.load_asset(kit.BASE+'/GateOpen')
def open_gate(x,y,yaw,group):
    actor=spawn(u.SkeletalMeshActor,'FortGatehouse',position(x,y),u.Rotator(yaw=-yaw))
    actor.set_folder_path(group)
    comp=actor.skeletal_mesh_component;comp.set_skeletal_mesh_asset(gate_mesh)
    comp.set_animation_mode(u.AnimationMode.ANIMATION_SINGLE_NODE)
    anim=comp.get_editor_property('animation_data')
    anim.anim_to_play=opening;anim.set_editor_property('saved_position',opening.get_play_length())
    anim.set_editor_property('saved_playing',False);anim.set_editor_property('saved_looping',False)
    comp.set_editor_property('animation_data',anim)
    # The skeletal kit has no per-pose walkable collision. Give the open arch fixed jambs.
    for sign in (-1,1):
        a=math.radians(yaw);dx=sign*1.98
        blocker=spawn(u.StaticMeshActor,'Gate pier collision',position(x+dx*math.cos(a),y+dx*math.sin(a),3.45),u.Rotator(yaw=-yaw))
        blocker.static_mesh_component.set_static_mesh(u.load_asset('/Engine/BasicShapes/Cube'))
        blocker.set_actor_scale3d(u.Vector(1.0,4.76,6.9));blocker.set_actor_hidden_in_game(True)
        blocker.static_mesh_component.set_visibility(False);blocker.set_folder_path(group)
    comp.set_collision_enabled(u.CollisionEnabled.NO_COLLISION)
for high,vertices,group in ((False,OUTER,'Outer curtain'),(True,INNER,'Citadel')):
    for name,x,y,z,yaw in ring(vertices,high):
        if name=='FortGatehouse':open_gate(x,y,yaw,group)
        else:add(name,x,y,z,yaw,group=group)
add_garrison(local)
add('KeepGabled',-28,15,group='Citadel')
add('CastlePennon',-33,17.5,15.16,18,group='Citadel')
for x,y in sorted(TOWN_GATES|{KEEP_GATE}):add('CastlePennon',x,y,7.75,16,group='Standards')
add('FortStairStone',-35,-4.2,0,0,(1,1,1.5),'Citadel')
for x,y,angle in [(-40,-49.2,0),(64.2,-16,90),(-49,54.2,180)]:add('FortStairWood',x,y,0,angle,group='Outer curtain')
for i,(kind,x,y,yaw) in enumerate(LOTS):
    if kind in ('mill','church'):
        add('Windmill' if kind=='mill' else 'Church',x,y,0,yaw,group='Town/Landmarks')
        continue
    barn=kind=='barn'
    z=2.95 if barn else 3.65
    factor=(.98,1.04,1.12,.93)[i%4]
    add('Barn' if barn else 'Farmhouse',x,y,0,yaw,(1,1,factor),'Town/Houses')
    add(('RoofTile','RoofHipped','RoofSlate')[i%3],x,y,z*factor,yaw,(1 if barn else .79,1 if barn else .95,1),'Town/Houses')
for x,y,yaw in [(-12,-34,3),(-7,-34,-2),(-2,-33,6),(-12,-25,176)]:add('MarketBooth',x,y,0,yaw,group='Town/Market')
for name,x,y,yaw,s in plantings():add(name,x,y,height(x,y),yaw,(s,s,s),'Landscape/Planting')
sun=spawn(u.DirectionalLight,'Afternoon sun',position(0,0,80),u.Rotator(pitch=-43,yaw=-38))
light=sun.light_component
light.set_editor_property('mobility',u.ComponentMobility.MOVABLE)
light.set_editor_property('intensity',4.0);light.set_editor_property('atmosphere_sun_light',True)
sky=spawn(u.SkyLight,'Sky fill',position(0,0,50))
sk=sky.light_component;sk.set_editor_property('mobility',u.ComponentMobility.MOVABLE)
sk.set_editor_property('source_type',u.SkyLightSourceType.SLS_SPECIFIED_CUBEMAP)
sk.set_editor_property('cubemap',u.load_asset('/Engine/MapTemplates/Sky/DaylightAmbientCubemap'))
sk.set_editor_property('intensity',.85)
spawn(u.SkyAtmosphere,'Sky',position(0,0,0))
fog=spawn(u.ExponentialHeightFog,'Valley haze',position(0,0,-6))
haze=fog.get_component_by_class(u.ExponentialHeightFogComponent)
haze.set_editor_property('fog_density',.011);haze.set_editor_property('start_distance',9000)
eye=position(47,-113,95);aim=position(-1,1,3)
rot=u.MathLibrary.find_look_at_rotation(eye,aim)
spawn(u.PlayerStart,'Town overlook',eye,rot)
u.get_editor_subsystem(u.UnrealEditorSubsystem).set_level_viewport_camera_info(eye,rot)
assert u.EditorLoadingAndSavingUtils.save_map(world,level)
u.log('CASTLE_TOWN_SAVED '+level)
