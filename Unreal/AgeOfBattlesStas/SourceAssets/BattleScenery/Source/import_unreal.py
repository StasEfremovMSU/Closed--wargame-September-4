"""Import the kit into the BattleScenery content plugin and build its review maps."""
import itertools
import json
import math
import os
from pathlib import Path
import unreal as ue

ROOT=Path(__file__).resolve().parents[1]
import sys
sys.path.insert(0,str(ROOT/'Source'))
from unreal_surfaces import make_surfaces

KIT=json.loads((ROOT/'Source'/'layout.json').read_text(encoding='utf-8'))
BASE='/BattleScenery'
ASSETS=ue.get_editor_subsystem(ue.EditorAssetSubsystem)
ACTORS=ue.get_editor_subsystem(ue.EditorActorSubsystem)
TOOLS=ue.AssetToolsHelpers.get_asset_tools()
EDIT=ue.MaterialEditingLibrary

def import_file(filename, folder, options=None):
    task=ue.AssetImportTask()
    for key,val in {'filename':str(ROOT/'Models'/filename),'destination_path':folder,
                    'automated':True,'replace_existing':True,'save':True}.items():
        task.set_editor_property(key,val)
    if options:
        task.set_editor_property('options',options)
        task.set_editor_property('factory',ue.FbxFactory())
    TOOLS.import_asset_tasks([task])
    path=folder+'/'+Path(filename).stem
    asset=ue.load_asset(path)
    if not asset:raise RuntimeError('No imported asset '+path+' '+str(task.imported_object_paths))
    return asset

def meshes(materials, names=None):
    ui=ue.FbxImportUI()
    for k,v in {'automated_import_should_detect_type':False,'mesh_type_to_import':ue.FBXImportType.FBXIT_STATIC_MESH,
                'import_mesh':True,'import_as_skeletal':False,'import_materials':False,'import_textures':False,
                'import_animations':False}.items():ui.set_editor_property(k,v)
    data=ui.get_editor_property('static_mesh_import_data')
    for k,v in {'combine_meshes':True,'auto_generate_collision':False,'generate_lightmap_u_vs':False,
                'reorder_material_to_fbx_order':True,'convert_scene':True,'convert_scene_unit':True}.items():data.set_editor_property(k,v)
    result={}
    for name in KIT['models'] if names is None else names:
        mesh=import_file(name+'.fbx',BASE+'/Meshes',ui)
        expected=KIT['models'][name]['materials']
        slots=mesh.get_editor_property('static_materials')
        imported=[str(slot.get_editor_property('imported_material_slot_name')) for slot in slots]
        # An FBX reimport can retain the old shader in a deleted slot. Resolve current sections by name.
        if not set(expected).issubset(imported):
            raise RuntimeError(f'{name} expected {expected}, imported {imported}')
        for index,label in enumerate(imported):
            if label in expected:
                mesh.set_material(index,materials[label])
        ASSETS.save_loaded_asset(mesh,False)
        result[name]=mesh
    return result

def axes(models):
    # Derive the horizontal FBX axis convention from asymmetric authored geometry.
    candidates=[]
    for a,b in ((0,1),(1,0)):
        for sx,sy in itertools.product((1,-1),repeat=2):
            errors=[]
            for name in ('RedoubtCorner','Windmill','Church','RiverBluff','CourtyardGate','Farmhouse'):
                box=models[name].get_bounding_box(); authored=KIT['models'][name]['bounds']
                for axis,sgn,mn,mx in ((a,sx,box.min.x,box.max.x),(b,sy,box.min.y,box.max.y),(2,1,box.min.z,box.max.z)):
                    lo,hi=sorted(t*sgn*100 for t in authored[axis])
                    errors.extend([abs(lo-mn),abs(hi-mx)])
            candidates.append((max(errors),a,b,sx,sy))
    err,a,b,sx,sy=min(candidates)
    if err>2:raise RuntimeError('Unexpected imported bounds '+str(sorted(candidates)[:2]))
    return a,b,sx,sy

def spawn(cls,label,pos,rotation=None):
    actor=ACTORS.spawn_actor_from_class(cls,pos,rotation or ue.Rotator())
    if not actor:raise RuntimeError('Failed to spawn '+label)
    actor.set_actor_label(label)
    return actor

def make_level(name,items,models,frame):
    a,b,sx,sy=frame
    def project(pos):return ue.Vector(sx*pos[a]*100,sy*pos[b]*100,pos[2]*100)
    parity=(1 if a==0 else -1)*sx*sy
    world=ue.EditorLoadingAndSavingUtils.new_blank_map(False)
    if not world:raise RuntimeError('No world')
    for item in items:
        obj=spawn(ue.StaticMeshActor,item['mesh'],project(item['xyz']),ue.Rotator(yaw=item['yaw']*parity))
        comp=obj.get_component_by_class(ue.StaticMeshComponent)
        comp.set_static_mesh(models[item['mesh']]);comp.set_collision_enabled(ue.CollisionEnabled.NO_COLLISION)
        size=item['scale']; obj.set_actor_scale3d(ue.Vector(size[a],size[b],size[2]))
    sun=spawn(ue.DirectionalLight,'Afternoon light',ue.Vector(0,0,3500),ue.Rotator(pitch=-42,yaw=-38))
    light=sun.get_component_by_class(ue.DirectionalLightComponent)
    light.set_editor_property('mobility',ue.ComponentMobility.MOVABLE)
    light.set_editor_property('intensity',6.0)
    light.set_editor_property('light_color',ue.Color(255,235,203,255))
    sky=spawn(ue.SkyLight,'Sky fill',ue.Vector(0,0,2500))
    sk=sky.get_component_by_class(ue.SkyLightComponent)
    sk.set_editor_property('mobility',ue.ComponentMobility.MOVABLE)
    sk.set_editor_property('source_type',ue.SkyLightSourceType.SLS_SPECIFIED_CUBEMAP)
    sk.set_editor_property('cubemap',ue.load_asset('/Engine/MapTemplates/Sky/DaylightAmbientCubemap'))
    sk.set_editor_property('intensity',1.25)
    fill=spawn(ue.DirectionalLight,'Diffuse sky bounce',ue.Vector(0,0,3200),ue.Rotator(pitch=-33,yaw=140))
    fill_light=fill.get_component_by_class(ue.DirectionalLightComponent)
    fill_light.set_editor_property('mobility',ue.ComponentMobility.MOVABLE)
    fill_light.set_editor_property('intensity',2.2)
    fill_light.set_editor_property('cast_shadows',False)
    fill_light.set_editor_property('atmosphere_sun_light',False)
    fill_light.set_editor_property('forward_shading_priority',-1)
    fill_light.set_editor_property('light_color',ue.Color(231,239,255,255))
    spawn(ue.SkyAtmosphere,'Atmosphere',ue.Vector(0,0,0))
    light.set_editor_property('atmosphere_sun_light',True)
    cam_names=('Officer','Overview') if name=='PoltavaReview' else ('Showcase','Crossing','Courtyard','Cliff')
    for camname in cam_names:
        view=KIT['cameras'][camname]
        pos=project(view['eye']); aim=project(view['target'])
        rotation=ue.MathLibrary.find_look_at_rotation(pos,aim)
        cam=spawn(ue.CameraActor,camname,pos,rotation)
        cam.get_component_by_class(ue.CameraComponent).set_field_of_view(view['fov'])
        if camname in ('Overview','Showcase'):
            cam.set_editor_property('auto_activate_for_player',ue.AutoReceiveInput.PLAYER0)
            ue.get_editor_subsystem(ue.UnrealEditorSubsystem).set_level_viewport_camera_info(pos,rotation)
            spawn(ue.PlayerStart,'Review start',pos,rotation)
    path=BASE+'/Maps/'+name
    if not ue.EditorLoadingAndSavingUtils.save_map(world,path):raise RuntimeError('Could not save '+path)
    return len(items)

def main():
    ue.SystemLibrary.execute_console_command(None,'Interchange.FeatureFlags.Import.FBX 0')
    ue.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous([BASE],True)
    for dest in ('Meshes','Materials','Maps'):ASSETS.make_directory(BASE+'/'+dest)
    if os.environ.get('BATTLE_SCENERY_LEVELS_ONLY')=='1':
        modelset={name:ue.load_asset(BASE+'/Meshes/'+name) for name in KIT['models']}
    else:
        modelset=meshes(make_surfaces(import_file,ASSETS,TOOLS))
    frame=axes(modelset)
    count={name:make_level(name,items,modelset,frame) for name,items in KIT['levels'].items()}
    report={'engine':ue.SystemLibrary.get_engine_version(),'mesh_count':len(modelset),'axes':frame,'placements':count}
    (ROOT/'Source'/'unreal_import.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    print('SCENERY_IMPORT_OK',report)

if __name__ == '__main__':
    main()
