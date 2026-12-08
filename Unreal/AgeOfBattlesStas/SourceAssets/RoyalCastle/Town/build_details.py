"""Blender 3.0, background mode. Build the terrain and the two small town props."""
import math,sys
from pathlib import Path
import bpy
from mathutils import Vector
src=Path(__file__).resolve().parent
sys.path.insert(0,str(src))
from layout import height
bpy.ops.wm.read_factory_settings(use_empty=True)
sc=bpy.context.scene
sc.unit_settings.system='METRIC';sc.unit_settings.scale_length=.01
mats={}
def mat(name):
    if name not in mats:mats[name]=bpy.data.materials.new(name)
    return mats[name]
def terrain_uv(v):
    if abs(v)>150:
        v=math.copysign(150-13*(1-math.cos((abs(v)-150)/45)),v)
    return (v+150)/300
def mesh(name,verts,faces,slots):
    data=bpy.data.meshes.new(name)
    data.from_pydata([tuple(a*100 for a in v) for v in verts],[],faces);data.update()
    ob=bpy.data.objects.new(name,data);sc.collection.objects.link(ob)
    labels=list(dict.fromkeys(slots))
    for label in labels:data.materials.append(mat(label))
    uv=data.uv_layers.new(name='SurfaceUV')
    for p,label in zip(data.polygons,slots):
        p.material_index=labels.index(label)
        for i in p.loop_indices:
            x,y,z=verts[data.loops[i].vertex_index]
            if name=='TownGround':a,b=terrain_uv(x),terrain_uv(y)
            elif abs(p.normal.z)>.65:a,b=x/2,y/2
            elif abs(p.normal.x)>.65:a,b=y/2,z/2
            else:a,b=x/2,z/2
            uv.data[i].uv=a,b
    return ob
def export(name,objects):
    bpy.ops.object.select_all(action='DESELECT')
    for ob in objects:ob.select_set(True)
    bpy.context.view_layer.objects.active=objects[0]
    bpy.ops.export_scene.fbx(filepath=str(src/(name+'.fbx')),use_selection=True,apply_scale_options='FBX_SCALE_UNITS',
        axis_forward='-Y',axis_up='Z',mesh_smooth_type='FACE',bake_anim=False,path_mode='STRIP')
def block(name,loc,dimensions,label):
    bpy.ops.mesh.primitive_cube_add(size=100,location=tuple(a*100 for a in loc))
    ob=bpy.context.object;ob.name=name;ob.dimensions=tuple(a*100 for a in dimensions)
    bpy.ops.object.transform_apply(location=False,rotation=False,scale=True)
    ob.data.materials.append(mat(label));return ob
skirts=[165,185,210,240,280,330,390,470,580,740,960,1260,1700,2200]
axis=[-a for a in reversed(skirts)]+list(range(-150,151,3))+skirts
n=len(axis)
verts=[(x,y,height(x,y)-.025) for y in axis for x in axis]
faces=[(j*n+i,j*n+i+1,(j+1)*n+i+1,(j+1)*n+i) for j in range(n-1) for i in range(n-1)]
export('TownGround',[mesh('TownGround',verts,faces,['Ground']*len(faces))])
parts=[]
for x in (-1.6,1.6):
    for y in (-.94,.94):parts.append(block('Post',(x,y,1.2),(.11,.11,2.4),'Timber'))
parts.append(block('Counter',(0,-.55,.80),(3.3,.80,.14),'Cedar'))
for x in (-1.3,1.3):parts.append(block('Leg',(x,-.55,.37),(.16,.60,.74),'Timber'))
for x in (-1,-.28,.6):
    parts.append(block('Crate',(x,-.53,1.03),(.58,.48,.30),'Timber'))
for i in range(10):
    x=-1.87+i*.374
    pts=[(x,-1.23,2.26),(x+.374,-1.23,2.26),(x+.374,0,2.96),(x,0,2.96),(x,1.23,2.26),(x+.374,1.23,2.26),
         (x,-1.23,2.02),(x+.374,-1.23,2.02)]
    roof=mesh('Awning',pts,[(0,1,2,3),(3,2,5,4),(0,6,7,1)],['Ochre' if i%2 else 'Limestone']*3)
    solid=roof.modifiers.new('Canvas thickness','SOLIDIFY');solid.thickness=2
    bpy.context.view_layer.objects.active=roof
    bpy.ops.object.modifier_apply(modifier=solid.name)
    uv=roof.data.uv_layers.active
    for f in roof.data.polygons:
        axis=max(range(3),key=lambda j:abs(f.normal[j]))
        for i in f.loop_indices:
            v=roof.data.vertices[roof.data.loops[i].vertex_index].co
            uv.data[i].uv=((v.y if axis==0 else v.x)/180,(v.y if axis==2 else v.z)/180)
    parts.append(roof)
export('MarketBooth',parts)
mast=block('Staff',(0,0,1.85),(.085,.085,3.70),'Cedar')
flag=mesh('Pennon',[(0,0,3.60),(.52,.12,3.55),(1.05,-.10,3.50),(1.76,.14,3.36),
    (1.05,-.10,3.12),(.52,.12,2.94),(0,0,2.88)],[(0,6,5,1),(1,5,4,2),(2,4,3)],['Ochre','Limestone','Ochre'])
solid=flag.modifiers.new('Double sided cloth','SOLIDIFY');solid.thickness=2
export('CastlePennon',[mast,flag])
