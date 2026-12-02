"""Run with Blender in background mode. Export metres, local pivots and a shared palette."""
import json
import math
import random
import sys
from pathlib import Path

import bpy
from mathutils import Vector

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'Source'))
from field_models import collection, field_details
from scenery_mesh import Mesh
from blender_surfaces import install_surfaces, fbx_colour_links

def terrain():
    m=Mesh()
    xs=[-66,-51,-37,-28,-23,-19,-16,-14,-12,-9,-6,-3,0,3,6,9,12,14,14.2,14.29,16,17.92,18,19,23,28,37,51,66]
    ys=[-53,-43,-32,-25,-20,-19,-15,-12.1,-12,-9,-6,-3,0,3,3.1,6,8.35,8.5,9.3,10.22,10.76,11.3,12.0,12.15,13,16,20,24,30,39,50,62]
    def height(x,y):
        if abs(x)<=9 and 8.5<=y<=12.0:
            return -.76
        if 14.29<=x<=17.92 and -19<=y<=3:
            return -.76
        return -.055
    pts=[(x,y,height(x,y)) for y in ys for x in xs]; faces=[];colors=[]
    for j in range(len(ys)-1):
        for i in range(len(xs)-1):
            x=(xs[i]+xs[i+1])/2;y=(ys[j]+ys[j+1])/2
            color='meadow'
            if abs(x)<11 and -12<y<5.9:color='soil' if abs(x)<8.7 and y<3.1 else 'clay'
            if abs(x)<4 and y<-11:color='clay'
            if y>17 and (math.cos(x*.17)+math.sin(y*.28)>.61):color='sod'
            if abs(x)<9.1 and 8.35<y<12.15:color='darksoil'
            a=j*len(xs)+i; b=a+len(xs)
            faces.append((a,a+1,b+1,b));colors.append(color)
    m.solid(pts,faces,colors)
    return m

def figure():
    m=Mesh()
    for x in (-.11,.11):
        m.post((x,0,.05),(x,0,.8),.085,.10,'coat',6)
        m.box((x,-.045,.085),(.18,.31,.16),'boots')
    m.post((0,0,.75),(0,0,1.35),.22,.205,'coat',8)
    for x in (-1,1):
        m.post((x*.19,0,1.29),(x*.255,-.035,.85),.08,.06,'coat',6)
    m.blob((0,0,1.49),(.13,.135,.18),231,['flesh','fleshlight'],6)
    m.box((0,0,1.64),(.39,.34,.06),'hat')
    m.post((0,0,1.64),(0,0,1.76),.135,.11,'hat',7)
    return m

def grass():
    m=Mesh(); rng=random.Random(301)
    for i in range(24):
        x,y=rng.uniform(-1.1,1.1),rng.uniform(-.63,.63)
        a=rng.uniform(0,math.tau); dx,dy=.044*math.cos(a),.044*math.sin(a)
        h=rng.uniform(.13,.45)
        m.solid([(x-dx,y-dy,0),(x+dx,y+dy,0),(x+.12*math.sin(a),y+.15*math.cos(a),h)],
                [(0,1,2),(2,1,0)],rng.choice(['lightgrass','sod','reed']))
    return m

def location(name,x,y,z=0,yaw=0,scale=(1,1,1)):
    return {'mesh':name,'xyz':[x,y,z],'yaw':yaw,'scale':list(scale)}

def poltava():
    arr=[location('ReviewGround',0,0)]
    for x in (-6,0,6):
        arr.extend([location('RedoubtStraight',x,6),location('Ditch',x,10.35)])
    arr.extend([location('RedoubtCorner',-12,6),location('RedoubtCorner',12,6,0,-90)])
    for x in (-12,12):
        for y in (0,-6):arr.append(location('RedoubtStraight',x,y,0,90 if x<0 else -90))
        arr.append(location('RedoubtEnd',x,-12,0,-90,(1,-1 if x<0 else 1,1)))
    for y in (-12,-6,0):
        arr.append(location('Ditch',16.2,y,0,-90))
    arr.append(location('DitchEnd',16.2,-17,0,-90))
    rng=random.Random(61)
    for i,x in enumerate(range(-48,49,6)):
        y=24+3*math.sin(i*.65)+rng.uniform(-1,1);sc=rng.uniform(.96,1.30)
        arr.append(location('WoodEdgeSparse' if i%4==0 else 'WoodEdgeDense',x,y,-.04,rng.randrange(-17,18),(sc,sc,sc)))
    for i,x in enumerate(range(-45,46,9)):
        arr.append(location('WoodEdgeDense',x,33+2*math.cos(i),-.04,i*17,(1.2,1.2,1.22)))
    for i,x in enumerate((-96,-48,0,48,96)):
        arr.append(location('Saddle' if i%2 else 'Ridge',x,52+3*math.sin(i),-.25,
                            (-9,5,0,-6,9)[i],(2.2,1.7,(1.8,2.4,1.9,2.6,2.1)[i])))
    for x,y,a in ((-3.1,-8,26),(-2.2,-7.2,40),(3,1.4,62),(4.1,1.2,85)):
        arr.append(location('ScaleFigure',x,y,0,a))
    for i in range(120):
        x=rng.uniform(-32,32);y=rng.uniform(-22,19)
        if abs(x)<14 and -15<y<13:continue
        arr.append(location('MeadowTuft',x,y,-.04,rng.randrange(360)))
    return arr

def courtyards():
    arr=[]
    # Distinct silhouettes: walled estate, tight yard, elongated farmstead.
    for index,(cx,cy) in enumerate(((-20,0),(9,2),(34,4))):
        length=[12,8,7][index]
        for shell,x,y,angle,top,roof,scale in (
            ('Farmhouse',cx-length*.5,cy+3,[90,0,0][index],3.65,
             ['RoofTile','RoofHipped','RoofSlate'][index],(.79,.95,1.0)),
            ('Barn',cx+length*.5,cy+5,[0,90,0][index],2.95,
             ['RoofSlate','RoofTile','RoofHipped'][index],(1,1,1))):
            arr.append(location(shell,x,y,0,angle))
            arr.append(location(roof,x,y,top,angle,scale))
        arr.append(location('CourtyardGate',cx,cy-5,0))
        for side in (-1,1):
            for i in range([2,1,2][index]):
                arr.append(location('ParkWall',cx+side*(4.4+4*i),cy-5))
        arr.append(location('HedgeLong',cx,cy+8))
    return arr

def showcase_ground(primary_names):
    m=Mesh(); holes=[]
    for name,length in (('Ditch',6),('DitchEnd',4)):
        i=primary_names.index(name); x=-54+(i%11)*10; y=-33+(i//11)*9
        holes.append((x-length/2,x+length/2,y-2,y+1.8))
    holes.append((-52,-42,-6,16))
    xs=sorted({-66,66,*[a for h in holes for a in h[:2]]})
    ys=sorted({-45,45,*[a for h in holes for a in h[2:]]})
    for x1,x2 in zip(xs,xs[1:]):
        for y1,y2 in zip(ys,ys[1:]):
            if any(l<=(x1+x2)/2<=r and b<=(y1+y2)/2<=t for l,r,b,t in holes):continue
            m.box(((x1+x2)/2,(y1+y2)/2,-.17),(x2-x1,y2-y1,.32),'meadow')
    m.box((-47,5,-1.34),(10,22,.20),'water')
    for edge,foot in ((-52,-50.5),(-42,-43.5)):
        pts=[(edge,-6,-.01),(edge,16,-.01),(foot,16,-1.27),(foot,-6,-1.27)]
        face=(0,1,2,3) if edge>foot else (3,2,1,0)
        m.solid(pts,[face],'soil')
    return m

def build_blender_scenes(data,objects):
    library_scene=bpy.context.scene
    library_scene.name='Parts'
    for level,items in data['levels'].items():
        scene=bpy.data.scenes.new(level)
        for item in items:
            obj=bpy.data.objects.new(item['mesh'],objects[item['mesh']].data)
            scene.collection.objects.link(obj)
            obj.location=item['xyz'];obj.scale=item['scale']
            obj.rotation_euler.z=math.radians(item['yaw'])
        world=bpy.data.worlds.new(level+' Sky')
        world.use_nodes=True
        world.node_tree.nodes.get('Background').inputs[0].default_value=(.55,.68,.78,1)
        world.node_tree.nodes.get('Background').inputs[1].default_value=.65
        scene.world=world
        sun_data=bpy.data.lights.new(level+' Sun','SUN')
        sun_data.energy=3.0;sun_data.angle=math.radians(9)
        sun=bpy.data.objects.new('Afternoon',sun_data);scene.collection.objects.link(sun)
        sun.rotation_euler=(math.radians(28),math.radians(-32),math.radians(-25))
        names=('Officer','Overview') if level=='PoltavaReview' else ('Cliff','Courtyard','Crossing','Showcase')
        for name in names:
            settings=data['cameras'][name];cam_data=bpy.data.cameras.new(name)
            cam=bpy.data.objects.new(name,cam_data);scene.collection.objects.link(cam)
            cam.location=settings['eye']
            cam.rotation_euler=(Vector(settings['target'])-cam.location).to_track_quat('-Z','Y').to_euler()
            cam_data.angle=math.radians(settings['fov']);cam_data.clip_end=350
            scene.camera=cam
        scene.render.engine='CYCLES';scene.cycles.samples=12
        scene.render.resolution_x=1400;scene.render.resolution_y=850
        scene.render.resolution_percentage=100
    bpy.context.window.scene=bpy.data.scenes['PoltavaReview']
    for area in bpy.context.screen.areas:
        if area.type=='VIEW_3D':area.spaces.active.region_3d.view_perspective='CAMERA'

def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    library=ROOT/'Models'; library.mkdir(exist_ok=True)
    mat=install_surfaces()
    models=collection(); primary_names=list(models)
    models.update({'ReviewGround':terrain(),'MeadowTuft':grass(),'ScaleFigure':figure()})
    models['ShowcaseGround']=showcase_ground(primary_names)
    plinth=Mesh()
    plinth.box((0,0,-.5),(6.2,4.45,1.),'stone')
    models['FarmPlinth']=plinth
    models.update(field_details())
    objects={};bounds={}
    for name,mesh in models.items():
        obj=mesh.object(name,mat);objects[name]=obj
        obj.data.calc_loop_triangles()
        bbox=list(zip(*(tuple(v.co) for v in obj.data.vertices)))
        bounds[name]={'bounds':[[min(a),max(a)] for a in bbox],'triangles':len(obj.data.loop_triangles),'materials':[m.name for m in obj.data.materials]}
        bpy.ops.object.select_all(action='DESELECT')
        obj.select_set(True);bpy.context.view_layer.objects.active=obj
        with fbx_colour_links(obj.data.materials):
            bpy.ops.export_scene.fbx(filepath=str(library/(name+'.fbx')),use_selection=True,
                axis_forward='-Y',axis_up='Z',use_mesh_modifiers=True,mesh_smooth_type='FACE',
                use_custom_props=False,add_leaf_bones=False,bake_anim=False,path_mode='RELATIVE')
    # Arrange the editable object library after the per-mesh exports.
    for i,(name,obj) in enumerate(objects.items()):
        obj.location=((i%6)*12,(i//6)*14,0)
        if name in ('ReviewGround','ShowcaseGround'):obj.hide_set(True);obj.hide_render=True
    for area in bpy.context.screen.areas:
        if area.type=='VIEW_3D':
            area.spaces.active.region_3d.view_distance=103
            area.spaces.active.region_3d.view_location=(29,30,0)
            area.spaces.active.shading.color_type='TEXTURE'
    bpy.ops.object.select_all(action='DESELECT')
    bpy.context.preferences.filepaths.save_version=0
    shelf=[location('ShowcaseGround',0,0)]+courtyards()
    for x in (-49,-45):shelf.append(location('BridgeSpan',x,5))
    for x in (-51,-47,-43):shelf.append(location('BridgeSupport',x,5))
    shelf.extend([location('BridgeApproach',-53,5),location('BridgeApproach',-41,5,0,180),
                  location('Sedge',-50.7,11,-.98),location('Sedge',-43.9,-1,-1.05)])
    for i,name in enumerate(primary_names):
        if name in ('Ridge','Saddle'):continue
        # Review each part at its own pivot on rows behind the three farm layouts.
        shelf.append(location(name,-54+(i%11)*10,-33+int(i/11)*9,1.55 if name=='BridgeSupport' else 0))
    shelf.extend([location('Ridge',-29,29),location('Saddle',6,29),location('Church',31,27),location('Windmill',46,24)])
    data={'palette':'T_FieldPalette','models':bounds,'primary':primary_names,
          'levels':{'PoltavaReview':poltava(),'FieldShowcase':shelf},
          'cameras':{'Officer':{'eye':[15.7,-23,2.25],'target':[7,-4,1.0],'fov':72},
                     'Overview':{'eye':[32,-42,33],'target':[0,2,.75],'fov':47},
                     'Showcase':{'eye':[68,-112,82],'target':[0,-1,0],'fov':60},
                     'Cliff':{'eye':[-8.8,-23.4,4.35],'target':[-4.5,-14.9,1.95],'fov':53},
                     'Courtyard':{'eye':[-16.7,-3.0,2.55],'target':[-25.4,2.8,2.35],'fov':66},
                     'Crossing':{'eye':[-58,-8,4.1],'target':[-46.7,5,.65],'fov':65}}}
    (ROOT/'Source'/'layout.json').write_text(json.dumps(data,indent=1),encoding='utf-8')
    build_blender_scenes(data,objects)
    bpy.ops.wm.save_as_mainfile(filepath=str(ROOT/'FieldScenery.blend'),compress=True)
    print('FIELD_MODEL_COUNT',len(primary_names),sum(bounds[k]['triangles'] for k in primary_names))
main()
