"""Reload the cooked-source assets without relying on the Blender export or importer state."""
import math
import unreal as ue
BASE='/BattleScenery/Meshes/AntiqueFortress'
def asset(name):
    result=ue.load_asset(BASE+'/'+name)
    assert result,name
    return result

def near(a,b,t=.02):
    return abs(a-b)<t

dimensions={'FortWall':(500,160,585.5),'FortWallHigh':(500,160,825.5),'FortWallLift':(500,160,240),
            'FortTower':(586,586,863.5),'FortTowerHigh':(586,586,1103.5),'FortTowerLift':(503.6,503.6,240),
            'FortWallDouble':(500,500,585.5),'FortWalkBridge':(500,170,548),'FortWallStair':(500,160,825.5)}
for suffix in ('End','Corner','Straight','Tee','Cross'):
    for name in ('FortTower','FortTowerHigh'):
        dimensions[name+suffix]=dimensions[name]
for name,(width,depth,height) in dimensions.items():
    mesh=asset(name)
    box=mesh.get_bounding_box()
    assert near(box.min.x,-width/2,.1) and near(box.max.x,width/2,.1), (name,box)
    assert near(box.min.y,-depth/2,.1) and near(box.max.y,depth/2,.1), (name,box)
    assert near(box.min.z,0,.1) and near(box.max.z,height,1.1),(name,box)
    assert mesh.get_num_tex_coords(0)>0 and mesh.get_num_triangles(0)>0
    assert all(slot.material_interface==asset('Materials/M_Fort'+str(slot.material_slot_name)) for slot in mesh.static_materials)
gate=asset('FortGatehouse')
assert all(slot.material_interface for slot in gate.materials), [(str(s.material_slot_name),str(s.material_interface)) for s in gate.materials]
clips={n:asset(n) for n in ('GateOpen','GateClose','GateCycle')}
assert all(c.get_editor_property('skeleton')==gate.skeleton for c in clips.values())
assert near(clips['GateOpen'].get_play_length(),2.5,.06)
assert near(clips['GateClose'].get_play_length(),2.5,.06)
assert near(clips['GateCycle'].get_play_length(),151/24,.06)
def pose(n,bone,t):
    return ue.AnimationLibrary.get_bone_pose_for_time(clips[n],bone,t,False)
def turns(a,b):
    qa,qb=a.rotation,b.rotation
    dot=abs(sum(getattr(qa,k)*getattr(qb,k) for k in ('x','y','z','w')))
    return math.degrees(2*math.acos(min(1,dot)))
for bone in ('Bridge','DoorL','DoorR','Grille'):
    start=pose('GateOpen',bone,0)
    opened=pose('GateOpen',bone,2.5)
    close_start=pose('GateClose',bone,0)
    closed=pose('GateClose',bone,2.5)
    assert turns(opened,close_start)<1 and turns(start,closed)<1,bone
    if bone=='Grille':
        assert near(opened.translation.z-start.translation.z,354,1),(start,opened)
        assert near(opened.translation.z,close_start.translation.z,1) and near(start.translation.z,closed.translation.z,1)
    else:
        assert 88<turns(start,opened)<94,(bone,start,opened)
unreal_world=ue.EditorLoadingAndSavingUtils.load_map('/BattleScenery/Maps/AntiqueFortressCourt')
assert unreal_world
actors=ue.get_editor_subsystem(ue.EditorActorSubsystem).get_all_level_actors()
figures=[a.get_actor_location() for a in actors if a.get_actor_label().startswith('Scale figure')]
for x0,rows in ((-500,[-12]),(500,[-120,0,120])):
    for y in rows:
        for x in (-180,-60,60,180):
            assert any(near(p.x,x0+x) and near(p.y,y) and near(p.z,480) for p in figures),(x0+x,y)
figure_mesh=ue.load_asset('/BattleScenery/Meshes/ScaleFigure')
bounds=figure_mesh.get_bounding_box()
for pos in figures:
    wide=pos.x>0
    cx=500 if wide else -500
    assert cx-250<=pos.x+bounds.min.x<pos.x+bounds.max.x<=cx+250
    ymin,ymax=(-221,221) if wide else (-80,51)
    assert ymin<=pos.y+bounds.min.y<pos.y+bounds.max.y<=ymax
assert bounds.max.x-bounds.min.x<120 and bounds.max.y-bounds.min.y<120, bounds
assert len(figures)==16
component=next(a.skeletal_mesh_component for a in actors if isinstance(a,ue.SkeletalMeshActor))
assert component.get_editor_property('animation_data').anim_to_play==clips['GateCycle']
for name,min_height,max_height in (('FortSiegeTower',700,740),('FortRam',270,295),('FortLadder',600,625)):
    mesh=asset(name)
    box=mesh.get_bounding_box()
    assert min_height<box.max.z<max_height and abs(box.min.z)<1.5,(name,box)
    assert mesh.get_num_tex_coords(0)>0 and mesh.get_num_triangles(0)>0
    assert all(slot.material_interface==asset('Materials/M_Fort'+str(slot.material_slot_name)) for slot in mesh.static_materials)
    assert sum(isinstance(a,ue.StaticMeshActor) and a.static_mesh_component.static_mesh==mesh for a in actors)==1
# Probe every actual corner in world space after FBX axis conversion and placement.
for x,y,level in ((-1000,0,480),(1000,0,480),(1000,-1000,480),(-1000,-1000,720)):
    tower=next(a for a in actors if a.get_actor_label().startswith('FortTower')
               and near(a.get_actor_location().x,x) and near(a.get_actor_location().y,y))
    ignore=[a for a in actors if a!=tower]
    for dx,dy in ((1,0),(-1,0),(0,1),(0,-1)):
        toward_court=dx*x<0 if dx else (dy<0 if y==0 else dy>0)
        start=ue.Vector(x+dx*280,y+dy*280,level+96)
        end=ue.Vector(x+dx*195,y+dy*195,level+96)
        hit=ue.SystemLibrary.line_trace_single(unreal_world,start,end,ue.TraceTypeQuery.TRACE_TYPE_QUERY1,
                         True,ignore,ue.DrawDebugTrace.NONE,True)
        assert bool(hit)!=toward_court,(x,y,dx,dy,toward_court,hit)
print('FORTRESS_RELOAD_OK',len(dimensions)+3,'static modules, 16 tower face probes, animated gate, 4 + 12 figures')
