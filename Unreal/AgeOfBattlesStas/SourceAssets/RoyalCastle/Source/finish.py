"""Blender 3.0: blender -b -P finish.py -- <Forma output directory> <standalone GLB directory>."""
from pathlib import Path
import math
import sys
import bpy
from mathutils import Vector, Matrix
from mathutils.bvhtree import BVHTree
from math import atan2,pi
root=Path(__file__).resolve().parents[1]
args=sys.argv[sys.argv.index('--')+1:]
raw,glbs=map(Path,args[:2])
towers_only='--towers-only' in args[2:] or '--verify-towers' in args[2:]
verify_only='--verify-towers' in args[2:]
tower_names={'TowerRound','TowerRoundHigh'}
bpy.ops.wm.read_factory_settings(use_empty=True)
sc=bpy.context.scene
with bpy.data.libraries.load(str(root.parent/'AntiqueFortress'/'AntiqueFortress.blend')) as (src,dst):
    dst.objects=['FortWall','FortWallHigh']
    dst.materials=['Ashlar','Cedar','Limestone','Paving','Iron']
walls={ob.name:ob for ob in dst.objects}
materials={m.name:m for m in dst.materials}
for name,col in [('Clay',(.42,.12,.06)),('Slate',(.2,.25,.3)),('Glass',(.055,.105,.115)),('Shadow',(.060,.041,.025))]:
    mat=bpy.data.materials.new(name)
    mat.diffuse_color=(*col,1)
    mat.use_nodes=True
    shader=mat.node_tree.nodes.get('Principled BSDF')
    shader.inputs['Base Color'].default_value=(*col,1)
    shader.inputs['Roughness'].default_value=.79 if name!='Glass' else .39
    if name in ('Clay','Slate'):
        node=mat.node_tree.nodes.new('ShaderNodeTexImage')
        node.image=bpy.data.images.load(str(root/'Source'/(name+'.png')))
        mat.node_tree.links.new(node.outputs['Color'],shader.inputs['Base Color'])
    materials[name]=mat
def select(ob):
    bpy.ops.object.select_all(action='DESELECT')
    ob.select_set(True)
    bpy.context.view_layer.objects.active=ob
def query(ob):
    mesh=ob.data
    return BVHTree.FromPolygons([v.co.copy() for v in mesh.vertices],[list(p.vertices) for p in mesh.polygons])
def floor(tree,x,y,start,height):
    p=tree.ray_cast(Vector((x,y,start)),Vector((0,0,-1)),18)[0]
    assert p is not None and abs(p.z-height)<.008,(x,y,start,height,p)
def check_tower(name, tree):
    h=4.8 if name=='TowerRound' else 7.2
    # Both wall walk approaches support a standing soldier over the join.
    for i in range(13):
        radius=1.65+(.84*i/12)
        for offset in (-.43,0,.43):
            floor(tree,-radius,offset,h+2.10,h)
            floor(tree,offset,radius,h+2.10,h)
    # Sample each 64 cm standing circle at the center and around the edge
    # for a floor, clear headroom and the original eave overhead.
    for x,y in [(1.47,-1.47),(-1.47,-1.47),(-1.47,1.47),(1.47,1.47)]:
        footprint=[(x,y)]
        for angle in range(0,360,15):
            a=math.radians(angle)
            footprint.append((x+.32*math.cos(a),y+.32*math.sin(a)))
        for px,py in footprint:
            floor(tree,px,py,h+2.10,h)
            hit=tree.ray_cast(Vector((px,py,h+.02)),Vector((0,0,1)),18)[0]
            assert hit is not None and h+2.10 < hit.z <= h+4.58,(
                name,'standing position needs clear headroom under the eave',px,py,hit)
    # The inner walkway connects both approaches and all four positions.
    for i in range(96):
        a=2*pi*i/96
        x,y=math.cos(a),math.sin(a)
        for radius in (1.65,1.90,2.15):
            floor(tree,radius*x,radius*y,h+2.10,h)
    # Sample the original full-width eave just inside the 32-sided
    # silhouette and beyond the framing.
    for i in range(64):
        a=2*pi*i/64
        x,y=math.cos(a),math.sin(a)
        hit=tree.ray_cast(Vector((2.95*x,2.95*y,h+2.10)),Vector((0,0,1)),18)[0]
        assert hit is not None and abs(hit.z-(h+4.648))<.015,(
            name,'missing full-width eave',a,hit)
    tip=tree.ray_cast(Vector((0,0,20)),Vector((0,0,-1)),18)[0]
    assert tip is not None and abs(tip.z-(h+7.25))<.008,(name,'finial height',tip)
    # Crenellated walls secure the exterior arc at a continuous sill.
    for i in range(32):
        a=2*pi*(i+.5)/32
        x,y=math.cos(a),math.sin(a)
        if (x<0 and abs(y)<.34) or (y>0 and abs(x)<.34):
            continue
        hit=tree.ray_cast(Vector((x*3.1,y*3.1,h+.42)),Vector((-x,-y,0)),.58)[0]
        assert hit is not None,(name,'missing outer guard',a)
    # Original RoofTurret mounting shoulder must remain seated all the way around.
    height=h+5.20
    for i in range(192):
        a=2*pi*i/192
        hit=tree.ray_cast(Vector((1.02*math.cos(a),1.02*math.sin(a),20)),Vector((0,0,-1)),18)[0]
        assert hit is not None and height+1.14 <= hit.z+.001 < height+1.20,(name,i,hit)
def check(name,ob):
    tree=query(ob)
    if name in tower_names:
        check_tower(name,tree)
    if name=='KeepTerrace':
        for x,y in [(-5,-2.5),(0,-2.5),(5,-2.5),(0,2.5),(5,2.5)]:
            for d in (-1.6,0,1.6): floor(tree,x+d,y,12,7.58)
        floor(tree,-5,2.5,17,15.16)
    if name=='KeepGabled':
        floor(tree,0,0,14,11.78)
        floor(tree,-5,2.5,18,15.16)
        floor(tree,-4.25,-1,18,10.93)
    if name=='BridgeRamp':
        for x in (-2.49,-1,0,1,2.49):floor(tree,x,0,4,.48*(x+2.5))
    if name=='BridgeArch':
        for x in (-2.49,-1,0,1,2.49):floor(tree,x,0,4,2.4)
        assert tree.ray_cast(Vector((0,-2,1.55)),Vector((0,1,0)),4)[0] is None
    if name=='BridgePier': floor(tree,0,0,2,.8)
    if name=='WallBartizan':
        tip=[v.co for v in ob.data.vertices if abs(v.co.z+1.49)<.001]
        assert tip and abs(max(v.y for v in tip)+min(v.y for v in tip))<.001
    if name=='RoofTurret':
        assert tree.ray_cast(Vector((0,0,-.1)),Vector((0,0,1)),.64)[0] is None
        assert abs(ob.dimensions.z-5.75*.85)<.001
objs={}
for file in sorted(raw.glob('*.glb')):
    name=file.stem
    if towers_only and name not in tower_names:
        continue
    bpy.ops.import_scene.gltf(filepath=str(file))
    parts=[o for o in bpy.context.selected_objects if o.type=='MESH']
    for ob in parts:
        mesh=ob.data
        shade=mesh.materials[0].name.split('.')[0]
        if shade not in materials: raise ValueError((ob.name,shade))
        mesh.materials.clear()
        mesh.materials.append(materials[shade])
        roundtower=name in tower_names
        deck=roundtower and ob.name.split('.')[0]=='Deck'
        if deck:mesh.materials.append(materials['Paving'])
        uv=mesh.uv_layers.active or mesh.uv_layers.new(name='SurfaceUV')
        fine_masonry = name in ('KeepTerrace','KeepTerraceBase','KeepUpperTower') or (name=='KeepGabled' and ob.name.startswith('Upper'))
        density = 3.5 if fine_masonry and shade in ('Ashlar','Paving') else 1
        for f in mesh.polygons:
            pts=[ob.matrix_world@mesh.vertices[mesh.loops[i].vertex_index].co for i in f.loop_indices]
            n=(pts[1]-pts[0]).cross(pts[2]-pts[0]).normalized()
            if deck and n.z>.98 and pts[0].z>(7.19 if name.endswith('High') else 4.79):f.material_index=1
            polar=roundtower or name in ('RoofTurret','WallBartizan')
            angles=[atan2(v.y,v.x)/(2*pi) for v in pts]
            if max(angles)-min(angles)>.5:angles=[a+1 if a<0 else a for a in angles]
            for j,(i,v) in enumerate(zip(f.loop_indices,pts)):
                if polar and shade in ('Clay','Slate'):u,t=angles[j]*(5 if roundtower else 2),v.z/2.4
                elif polar and abs(n.z)<.72:u,t=angles[j]*(5 if roundtower else 2),v.z/3.2
                elif shade=='Clay' and ob.name.startswith('HallRoof') and abs(n.z)>.5:u,t=v.x/3.15,abs(v.y)/2.65
                elif abs(n.z)>.65:u,t=v.x/3.2,v.y/3.2
                elif abs(n.x)>abs(n.y):u,t=v.y/3.2,v.z/3.2
                else:u,t=v.x/3.2,v.z/3.2
                uv.data[i].uv=(density*u,density*t)
    bpy.ops.object.select_all(action='DESELECT')
    for ob in parts:ob.select_set(True)
    bpy.context.view_layer.objects.active=parts[0]
    if len(parts)>1:bpy.ops.object.join()
    ob=bpy.context.object
    bpy.ops.object.transform_apply(location=True,rotation=True,scale=True)
    ob.name=name;ob.data.name=name
    check(name,ob)
    if verify_only:
        print('VERIFIED',name,'access, four covered standing positions, canopy, guard, RoofTurret mount',flush=True)
        objs[name]=ob
        continue
    bpy.ops.export_scene.gltf(filepath=str(glbs/(name+'.glb')),export_format='GLB',use_selection=True)
    metre_mesh=ob.data
    cm_mesh=metre_mesh.copy()
    cm_mesh.transform(Matrix.Scale(100,4))
    ob.data=cm_mesh
    sc.unit_settings.system='METRIC'
    sc.unit_settings.scale_length=.01
    bpy.ops.export_scene.fbx(filepath=str(root/'Models'/(name+'.fbx')),use_selection=True,axis_forward='-Y',axis_up='Z',apply_unit_scale=True,apply_scale_options='FBX_SCALE_UNITS',mesh_smooth_type='FACE',bake_anim=False,path_mode='STRIP')
    ob.data=metre_mesh
    bpy.data.meshes.remove(cm_mesh)
    sc.unit_settings.scale_length=1
    ob.data.calc_loop_triangles()
    print('VERIFIED',name,len(ob.data.loop_triangles),tuple(round(v,3) for v in ob.dimensions),flush=True)
    objs[name]=ob;sc.collection.objects.unlink(ob) if ob.name in sc.collection.objects else [c.objects.unlink(ob) for c in list(ob.users_collection)]
if towers_only:
    assert set(objs)==tower_names,set(objs)
    sys.exit(0)
sc.world=bpy.data.worlds.new('Studio')
sc.world.use_nodes=True
sky=sc.world.node_tree.nodes.get('Background')
sky.inputs[0].default_value=(.72,.80,.92,1)
sky.inputs[1].default_value=.55
bpy.ops.mesh.primitive_plane_add(size=350,location=(0,0,-.015))
gm=bpy.data.materials.new('Ground');gm.diffuse_color=(.21,.20,.174,1)
bpy.context.object.data.materials.append(gm)
sc.render.engine='CYCLES';sc.cycles.samples=16;sc.cycles.use_denoising=True
sc.render.resolution_percentage=100
sc.render.image_settings.file_format='PNG'
bpy.ops.object.light_add(type='SUN')
sun=bpy.context.object;sun.rotation_euler=(.57,-.49,-.35);sun.data.energy=3.0;sun.data.angle=.18
bpy.ops.object.camera_add()
cam=bpy.context.object;sc.camera=cam;cam.data.type='ORTHO'
placed=[]
def place(name,xyz,yaw=0):
    src=walls[name] if name in walls else objs[name]
    ob=src.copy();sc.collection.objects.link(ob)
    if name in walls:ob.scale=(.01,)*3
    ob.rotation_mode='XYZ';ob.location=xyz;ob.rotation_euler.z=math.radians(yaw);placed.append(ob)
    return ob
def render(title,span,pos,focus,w,h):
    cam.location=pos;cam.rotation_euler=(Vector(focus)-cam.location).to_track_quat('-Z','Y').to_euler()
    cam.data.ortho_scale=span;sc.render.resolution_x=w;sc.render.resolution_y=h
    sc.render.filepath=str(root/'Previews'/(title+'.png'));bpy.ops.render.render(write_still=True)
    for o in placed:bpy.data.objects.remove(o,do_unlink=True)
    placed.clear()
place('KeepGabled',(-9,-5,0));place('KeepTerrace',(9,6,0))
render('Keeps',47,(20,-55,36),(0,0,7.0),1500,990)
# Same shoe seats over the 5 m roof and its 2.4 m raised counterpart.
def mount_turret(host, x, y, height):
    place(host,(x,y,0))
    place('RoofTurret',(x,y,height))
mount_turret('TowerRoundHigh',2,1,12.40)
place('FortWallHigh',(-3,1,0));place('WallBartizan',(-3,.20,7.2))
place('FortWallHigh',(2,6,0),90)
mount_turret('TowerRound',-9,-2,10.00)
render('Towers',32,(13,-35,19),(-3,1.8,8.6),1400,1020)
place('FortWall',(0,0,0))
place('WallBartizan',(0,-.8,4.8))
render('BartizanDetail',8.4,(6,-13,7.4),(0,-.6,5.75),980,940)
for x in (-2.5,2.5):place('BridgeArch',(x,0,0))
for x in (-5,0,5):place('BridgePier',(x,0,0))
place('BridgeRamp',(-7.5,0,0));place('BridgeRamp',(7.5,0,0),180)
bpy.context.view_layer.update()
for ob,x in zip(placed[-2:],(-10,10)):
    v=ob.matrix_world@Vector((-2.5,0,0))
    assert abs(v.x-x)<.002 and abs(v.z)<.002,(ob.name,v)
render('Bridge',24,(12,-25,11),(0,0,1.05),1350,620)
