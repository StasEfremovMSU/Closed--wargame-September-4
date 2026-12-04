"""Run in the Unreal Python commandlet against installed assets and collision."""
import unreal as ue

world=ue.EditorLoadingAndSavingUtils.load_map('/BattleScenery/Maps/PalaepaphosGateCourt')
assert world and 'PalaepaphosGateCourt' in world.get_name(), 'Gate court level missing'
actors=ue.get_editor_subsystem(ue.EditorActorSubsystem).get_all_level_actors()
by_name={a.get_actor_label():a for a in actors}
for name in ('FortGateBent','FortWallPlain','FortStairStone','FortStairWood'):
    actor=by_name[name]
    mesh=actor.static_mesh_component.static_mesh
    assert mesh.get_name()==name and mesh.get_num_tex_coords(0)>0
    assert all(s.material_interface for s in mesh.static_materials)
    assert mesh.get_editor_property('body_setup').get_editor_property('collision_trace_flag')==ue.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE

def sweep(a,b,exclude=()):
    return ue.SystemLibrary.capsule_trace_single(world,ue.Vector(*a),ue.Vector(*b),32,82,
        ue.TraceTypeQuery.TRACE_TYPE_QUERY1,True,list(exclude),ue.DrawDebugTrace.NONE,False)

def top(x,y):
    hit=ue.SystemLibrary.line_trace_single(world,ue.Vector(x,y,1000),ue.Vector(x,y,-10),
        ue.TraceTypeQuery.TRACE_TYPE_QUERY1,True,[],ue.DrawDebugTrace.NONE,False)
    assert hit,(x,y)
    return hit.to_tuple()[5].z

assert abs(top(0,0)-6)<2, 'court must be open to the sky'
for side in (-1,1):
    x,y=side*562.5,side*736
    assert abs(top(x,y)-573)<2, ('missing low merlon',x,y)
    assert abs(top(x+40,y)-524)<2, ('missing notch',x,y)
    assert abs(top(side*741,0)-480)<2, 'wall joint must stay open'
    assert abs(top(side*1000,63)-480)<2, 'separate wall must stay plain'

# Positions are on the ground route, in Unreal centimetres. Sweep a figure both ways.
route=[(-250,800,102),(-250,0,102),(250,0,102),(250,-800,102)]
for a,b in zip(route,route[1:]):
    assert not sweep(a,b) and not sweep(b,a),(a,b)
assert sweep((-250,800,102),(-250,-800,102))
assert sweep((250,800,102),(250,-800,102))
for name in ('FortStairStone','FortStairWood'):
    actor=by_name[name]
    x,y=actor.get_actor_location().x,actor.get_actor_location().y
    # Trace the full walking lane at tread centres, plus the adjoining wall and courtyard.
    samples=[(y+24,480),(y-50,480)]+[(y-100-30*(i+.5),16*(30-i)) for i in range(30)]+[(y-1030,0)]
    points=[]
    for yy,h in samples:
        hit=ue.SystemLibrary.line_trace_single(world,ue.Vector(x,yy,600),ue.Vector(x,yy,-10),
            ue.TraceTypeQuery.TRACE_TYPE_QUERY1,True,[],ue.DrawDebugTrace.NONE,False)
        assert hit and abs(hit.to_tuple()[5].z-h)<2,(name,yy,h,hit)
        points.append((x,yy,h+105))
    for a,b in zip(points,points[1:]):
        assert not sweep(a,b) and not sweep(b,a),(name,a,b)
# Both plain sections butt against usable square-tower doorways at deck height.
for side in (-1,1):
    a,b=(side*1175,0,568),(side*1375,0,568)
    assert not sweep(a,b) and not sweep(b,a),(a,b)
print('GATECOURT_OK 4 modular assets, dogleg in both directions, 2 complete stair walks and wall joints')
