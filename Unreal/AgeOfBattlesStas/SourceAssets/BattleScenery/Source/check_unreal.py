"""Reload the saved maps, verify placed meshes, and capture the review cameras."""
from pathlib import Path
import json
import os
import unreal as ue

ROOT=Path(__file__).resolve().parents[1]
KIT=json.loads((ROOT/'Source'/'layout.json').read_text(encoding='utf-8'))
BASE='/BattleScenery'
OUT=ROOT/'Previews'
OUT.mkdir(exist_ok=True)
actors=ue.get_editor_subsystem(ue.EditorActorSubsystem)
levels=ue.get_editor_subsystem(ue.LevelEditorSubsystem)
capture_names={'PoltavaReview':('Officer','Overview'),'FieldShowcase':('Showcase','Crossing','Courtyard','Cliff')}

def capture(world,cam):
    label=cam.get_actor_label()
    actor=actors.spawn_actor_from_class(ue.SceneCapture2D,cam.get_actor_location(),cam.get_actor_rotation())
    part=actor.get_component_by_class(ue.SceneCaptureComponent2D)
    target=ue.RenderingLibrary.create_render_target2d(world,1400,850,ue.TextureRenderTargetFormat.RTF_RGBA8_SRGB)
    target.set_editor_property('target_gamma',2.2)
    part.set_editor_property('texture_target',target)
    part.set_editor_property('capture_source',ue.SceneCaptureSource.SCS_FINAL_COLOR_LDR)
    part.set_editor_property('fov_angle',cam.get_component_by_class(ue.CameraComponent).get_editor_property('field_of_view'))
    part.set_editor_property('capture_every_frame',False)
    part.set_editor_property('capture_on_movement',False)
    pp=part.get_editor_property('post_process_settings')
    for key,value in [('override_auto_exposure_min_brightness',True),('override_auto_exposure_max_brightness',True),
                      ('auto_exposure_min_brightness',0.),('auto_exposure_max_brightness',0.),
                      ('override_auto_exposure_bias',True),('auto_exposure_bias',-.25)]:
        pp.set_editor_property(key,value)
    part.set_editor_property('post_process_settings',pp)
    part.capture_scene()
    ue.RenderingLibrary.export_render_target(world,target,str(OUT),label+'.png')
    actors.destroy_actor(actor)
    if not (OUT/(label+'.png')).is_file():raise RuntimeError('No capture for '+label)

def main():
    ue.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous([BASE],True)
    render=os.environ.get('BATTLE_SCENERY_VERIFY_ONLY')!='1'
    families={name for data in KIT['models'].values() for name in data['materials']}
    for name in families:
        material=ue.load_asset(BASE+'/Materials/'+name)
        family=name.removeprefix('MI_Field_')
        for label,suffix in (('Albedo','C'),('Normal','N'),('OcclusionRoughnessMetallic','ORM')):
            tex=ue.MaterialEditingLibrary.get_material_instance_texture_parameter_value(material,label)
            if not tex or tex.get_name()!=f'T_Field_{family}_{suffix}':
                raise RuntimeError(f'{name} has a missing {label} texture')
            if tex.get_editor_property('srgb') != (suffix=='C'):
                raise RuntimeError(f'{name}: incorrect colour space on {label}')
    print('SCENERY_SURFACES_OK',len(families),'surface families')
    report={}
    for level,labels in capture_names.items():
        if not levels.load_level(BASE+'/Maps/'+level):raise RuntimeError('Failed to reopen '+level)
        world=ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
        objs=actors.get_all_level_actors()
        meshes=[a for a in objs if isinstance(a,ue.StaticMeshActor)]
        if len(meshes)!=len(KIT['levels'][level]):raise RuntimeError('Wrong number of mesh instances '+level)
        expected=sorted(row['mesh'] for row in KIT['levels'][level])
        actual=[]
        for a in meshes:
            c=a.get_component_by_class(ue.StaticMeshComponent)
            mesh=c.get_editor_property('static_mesh')
            if mesh is None: raise RuntimeError(a.get_actor_label())
            expected_mats=set(KIT['models'][mesh.get_name()]['materials'])
            applied={c.get_material(i).get_name() for i in range(c.get_num_materials()) if c.get_material(i)}
            if not expected_mats.issubset(applied): raise RuntimeError(f'{mesh.get_name()}: {applied}')
            if mesh.get_num_tex_coords(0)<2:
                raise RuntimeError(mesh.get_name()+' has no tint UVs')
            if mesh.get_num_sections(0)!=len(expected_mats): raise RuntimeError(mesh.get_name()+' has unexpected draw sections')
            actual.append(mesh.get_name())
        if sorted(actual)!=expected:raise RuntimeError('Unexpected mesh set '+level)
        if render:ue.AutomationLibrary.finish_loading_before_screenshot()
        for label in labels:
            cam=next(a for a in objs if isinstance(a,ue.CameraActor) and a.get_actor_label()==label)
            if render:capture(world,cam)
        report[level]={'placements':len(meshes),'cameras':labels}
    print('SCENERY_RELOAD_OK',report)

main()
