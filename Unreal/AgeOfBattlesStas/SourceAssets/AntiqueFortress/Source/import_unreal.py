"""Run in the Unreal Python commandlet; install the kit and build a playable review level."""
from pathlib import Path
import unreal as ue

ROOT=Path(__file__).resolve().parents[1]
BASE='/BattleScenery/Meshes/AntiqueFortress'
MAT=BASE+'/Materials'
TEX=BASE+'/Textures'
TOOLS=ue.AssetToolsHelpers.get_asset_tools()
ASSETS=ue.get_editor_subsystem(ue.EditorAssetSubsystem)
ACTORS=ue.get_editor_subsystem(ue.EditorActorSubsystem)
EDIT=ue.MaterialEditingLibrary


def ensure(name, folder, cls, factory):
    return ue.load_asset(folder+'/'+name) if ASSETS.does_asset_exist(folder+'/'+name) else TOOLS.create_asset(name,folder,cls,factory())


def imported(file, folder, options=None):
    task=ue.AssetImportTask()
    for key,value in dict(filename=str(file), destination_path=folder, automated=True,
                          replace_existing=True,save=True).items():
        task.set_editor_property(key,value)
    if options:
        task.options=options
        task.factory=ue.FbxFactory()
    TOOLS.import_asset_tasks([task])
    path=folder+'/'+file.stem
    asset=ue.load_asset(path)
    if not asset:
        raise RuntimeError(f'{path} failed: {task.imported_object_paths}')
    return asset


def surfaces():
    mats={}
    for name in ('Ashlar','Limestone','Paving','Cedar','Iron','Ochre'):
        mat=ensure('M_Fort'+name,MAT,ue.Material,ue.MaterialFactoryNew)
        EDIT.delete_all_material_expressions(mat)
        if name=='Ochre':
            node=EDIT.create_material_expression(mat,ue.MaterialExpressionConstant3Vector,-300,0)
            node.constant=ue.LinearColor(.31,.055,.024,1)
            EDIT.connect_material_property(node,'',ue.MaterialProperty.MP_BASE_COLOR)
        else:
            for i,channel in enumerate(('Color','Normal','ORM')):
                image=imported(ROOT/'Textures'/f'T_{name}_{channel}.png',TEX)
                if channel!='Color':
                    image.set_editor_property('srgb',False)
                    image.set_editor_property('compression_settings',
                        ue.TextureCompressionSettings.TC_NORMALMAP if channel=='Normal' else ue.TextureCompressionSettings.TC_MASKS)
                if channel=='Normal':
                    image.set_editor_property('flip_green_channel',True)
                ASSETS.save_loaded_asset(image,False)
                node=EDIT.create_material_expression(mat,ue.MaterialExpressionTextureSample,-350,250*i)
                node.texture=image
                node.sampler_type={'Color':ue.MaterialSamplerType.SAMPLERTYPE_COLOR,
                    'Normal':ue.MaterialSamplerType.SAMPLERTYPE_NORMAL,'ORM':ue.MaterialSamplerType.SAMPLERTYPE_MASKS}[channel]
                outputs={'Color':[('RGB','BASE_COLOR')],'Normal':[('RGB','NORMAL')],
                         'ORM':[('R','AMBIENT_OCCLUSION'),('G','ROUGHNESS'),('B','METALLIC')]}
                for pin,prop in outputs[channel]:
                    EDIT.connect_material_property(node,pin,getattr(ue.MaterialProperty,'MP_'+prop))
        EDIT.set_base_material_usage(mat,ue.MaterialUsage.MATUSAGE_SKELETAL_MESH)
        EDIT.set_base_material_usage(mat,ue.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
        EDIT.recompile_material(mat)
        ASSETS.save_loaded_asset(mat,False)
        mats[name]=mat
    return mats


def options(kind):
    ui=ue.FbxImportUI()
    ui.automated_import_should_detect_type=False
    ui.mesh_type_to_import=kind
    ui.import_materials=False
    ui.import_textures=False
    return ui


def apply(obj,mats,skinned=False):
    key='materials' if skinned else 'static_materials'
    assigned=[]
    for slot in obj.get_editor_property(key):
        label=str(slot.get_editor_property('imported_material_slot_name'))
        slot.set_editor_property('material_interface',mats[label])
        assigned.append(slot)
    obj.set_editor_property(key,assigned)
    for slot in obj.get_editor_property(key):
        assert slot.material_interface==mats[str(slot.get_editor_property('imported_material_slot_name'))]
    ASSETS.save_loaded_asset(obj,False)


def spawn(cls,label,pos,rotation=None):
    actor=ACTORS.spawn_actor_from_class(cls,ue.Vector(*pos),rotation or ue.Rotator())
    actor.set_actor_label(label)
    return actor


def review(meshes,gate,cycle):
    world=ue.EditorLoadingAndSavingUtils.new_blank_map(False)
    def put(mesh,label,pos,yaw=0):
        a=spawn(ue.StaticMeshActor,label,pos,ue.Rotator(yaw=yaw))
        a.static_mesh_component.set_static_mesh(mesh)
        return a
    # In Unreal the FBX front (-Y in Blender) faces +Y.
    for name,x,y,yaw in (
        ('FortTower',-1000,0,0),('FortWall',-500,0,0),
        ('FortWallDouble',500,0,0),('FortTower',1000,0,0),
        ('FortWalkBridge',1000,-500,90),('FortTower',1000,-1000,0),
        ('FortWall',500,-1000,180),('FortWallHigh',-500,-1000,180),
        ('FortTowerHigh',-1000,-1000,0),('FortWallStair',0,-1000,180),('FortWall',-1000,-500,90)):
        put(meshes[name],name,(x,y,0),yaw)
    for xcenter,rows in ((-500,[-12]),(500,[-120,0,120])):
        for y in rows:
            for x in (-180,-60,60,180):
                put(ue.load_asset('/BattleScenery/Meshes/ScaleFigure'),'Scale figure',(xcenter+x,y,480))
    a=spawn(ue.SkeletalMeshActor,'Gatehouse — opening and closing',(0,0,0))
    comp=a.skeletal_mesh_component
    comp.set_skeletal_mesh_asset(gate)
    comp.set_animation_mode(ue.AnimationMode.ANIMATION_SINGLE_NODE)
    data=comp.get_editor_property('animation_data')
    data.anim_to_play=cycle
    data.saved_looping=True
    data.saved_playing=True
    comp.set_editor_property('animation_data',data)
    ground=put(ue.load_asset('/Engine/BasicShapes/Cube'),'Review ground',(0,-750,-60))
    ground.set_actor_scale3d(ue.Vector(100,85,1.2))
    ground.static_mesh_component.set_material(0,ue.load_asset(MAT+'/M_FortLimestone'))
    sun=spawn(ue.DirectionalLight,'Afternoon',(0,0,3200),ue.Rotator(pitch=-45,yaw=-135))
    light=sun.get_component_by_class(ue.DirectionalLightComponent)
    light.set_editor_property('mobility',ue.ComponentMobility.MOVABLE)
    light.set_editor_property('intensity',4.2)
    sky=spawn(ue.SkyLight,'Sky fill',(0,0,2000))
    sc=sky.get_component_by_class(ue.SkyLightComponent)
    sc.set_editor_property('mobility',ue.ComponentMobility.MOVABLE)
    sc.set_editor_property('source_type',ue.SkyLightSourceType.SLS_SPECIFIED_CUBEMAP)
    sc.set_editor_property('cubemap',ue.load_asset('/Engine/MapTemplates/Sky/DaylightAmbientCubemap'))
    sc.set_editor_property('intensity',1.25)
    spawn(ue.SkyAtmosphere,'Sky',(0,0,0))
    eye=ue.Vector(-2000,3100,2060)
    rotation=ue.MathLibrary.find_look_at_rotation(eye,ue.Vector(0,-360,360))
    camera=spawn(ue.CameraActor,'Fortress overview',(eye.x,eye.y,eye.z),rotation)
    camera.set_editor_property('auto_activate_for_player',ue.AutoReceiveInput.PLAYER0)
    spawn(ue.PlayerStart,'Review start',(eye.x,eye.y,eye.z),rotation)
    ue.get_editor_subsystem(ue.UnrealEditorSubsystem).set_level_viewport_camera_info(eye,rotation)
    if not ue.EditorLoadingAndSavingUtils.save_map(world,'/BattleScenery/Maps/AntiqueFortressCourt'):
        raise RuntimeError('Review level could not be saved')


def main():
    ue.SystemLibrary.execute_console_command(None,'Interchange.FeatureFlags.Import.FBX 0')
    ue.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous(['/BattleScenery'],True)
    for folder in (BASE,MAT,TEX,'/BattleScenery/Maps'):
        ASSETS.make_directory(folder)
    mats=surfaces()
    ui=options(ue.FBXImportType.FBXIT_STATIC_MESH)
    ui.import_mesh=True
    ui.import_as_skeletal=False
    ui.import_animations=False
    ui.static_mesh_import_data.combine_meshes=True
    ui.static_mesh_import_data.auto_generate_collision=False
    meshes={}
    for file in sorted((ROOT/'Models').glob('Fort*.fbx')):
        if file.stem=='FortGatehouse':
            continue
        obj=imported(file,BASE,ui)
        apply(obj,mats)
        body=obj.get_editor_property('body_setup')
        body.set_editor_property('collision_trace_flag',ue.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
        ASSETS.save_loaded_asset(obj,False)
        box=obj.get_bounding_box()
        expected=586 if file.stem in ('FortTower','FortTowerHigh') else 500
        assert abs(box.max.x-box.min.x-expected)<2, (file,box)
        meshes[file.stem]=obj
    # The source mesh file and each animation have matching bone names and rest pose.
    ui=options(ue.FBXImportType.FBXIT_SKELETAL_MESH)
    ui.import_mesh=True
    ui.import_as_skeletal=True
    ui.import_animations=False
    ui.create_physics_asset=False
    gate=imported(ROOT/'Models'/'FortGatehouse.fbx',BASE,ui)
    apply(gate,mats,True)
    assert gate.skeleton and ASSETS.save_loaded_asset(gate.skeleton,False), 'Missing gate skeleton'
    print('FORT_GATE_SKELETON',gate.skeleton.get_path_name())
    ui=options(ue.FBXImportType.FBXIT_ANIMATION)
    ui.import_as_skeletal=True
    ui.import_mesh=False
    ui.import_animations=True
    ui.skeleton=gate.skeleton
    clips={}
    for name in ('GateOpen','GateClose','GateCycle'):
        clip=imported(ROOT/'Models'/(name+'.fbx'),BASE,ui)
        assert isinstance(clip,ue.AnimSequence) and clip.get_editor_property('skeleton')==gate.skeleton
        assert clip.get_play_length()>2.4, (name,clip.get_play_length())
        clips[name]=clip
    ASSETS.save_loaded_asset(gate,False)
    review(meshes,gate,clips['GateCycle'])
    print('FORTRESS_INSTALL_OK',len(meshes),[(k,v.get_play_length()) for k,v in clips.items()])

main()

