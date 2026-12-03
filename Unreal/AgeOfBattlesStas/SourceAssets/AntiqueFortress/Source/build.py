"""Blender 3.0+. Author in metres, export in centimetres for the Unreal FBX importer."""
import json
import math
from pathlib import Path
import bpy
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[1]
MODELS = ROOT/'Models'
MODELS.mkdir(exist_ok=True)
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.unit_settings.system = 'METRIC'
scene.unit_settings.scale_length = .01
scene.render.fps = 24
materials = {}
for name in ('Ashlar','Limestone','Paving','Cedar','Iron','Ochre'):
    mat = bpy.data.materials.new(name)
    materials[name] = mat
    mat.diffuse_color = {'Ashlar':(.32,.26,.18,1),'Limestone':(.48,.40,.29,1),'Paving':(.36,.31,.24,1),
                         'Cedar':(.21,.105,.05,1),'Iron':(.07,.08,.08,1),'Ochre':(.31,.055,.024,1)}[name]
    mat.use_nodes = True
    nodes = mat.node_tree.nodes
    link = mat.node_tree.links.new
    shader = nodes['Principled BSDF']
    if name == 'Ochre':
        shader.inputs['Base Color'].default_value = (.31,.055,.024,1)
        shader.inputs['Roughness'].default_value = .83
        continue
    for channel in ('Color','Normal','ORM'):
        image = bpy.data.images.load(str(ROOT/'Textures'/f'T_{name}_{channel}.png'))
        if channel != 'Color':
            image.colorspace_settings.name = 'Non-Color'
        image.pack()
        node = nodes.new('ShaderNodeTexImage')
        node.image = image
        if channel == 'Color':
            link(node.outputs['Color'],shader.inputs['Base Color'])
        elif channel == 'Normal':
            normal = nodes.new('ShaderNodeNormalMap')
            link(node.outputs['Color'],normal.inputs['Color'])
            link(normal.outputs['Normal'],shader.inputs['Normal'])
        else:
            split = nodes.new('ShaderNodeSeparateRGB')
            link(node.outputs['Color'],split.inputs[0])
            link(split.outputs['G'],shader.inputs['Roughness'])
            link(split.outputs['B'],shader.inputs['Metallic'])

class Part:
    def __init__(self):
        self.vertices, self.faces, self.shades, self.weights = [], [], [], {}
        self.bone = 'Frame'

    def solid(self, points, faces, mat):
        start = len(self.vertices)
        self.vertices.extend(points)
        self.faces.extend(tuple(start+i for i in f) for f in faces)
        self.shades.extend([mat]*len(faces))
        self.weights.setdefault(self.bone,[]).extend(range(start,len(self.vertices)))

    def block(self, x,y,z, width,depth,height, mat='Ashlar', taper=0):
        points = [(x+sx*(width/2-t), y+sy*(depth/2-t), z+h)
                  for h,t in ((0,0),(height,taper))
                  for sx,sy in ((-1,-1),(1,-1),(1,1),(-1,1))]
        self.solid(points,[(3,2,1,0),(4,5,6,7),(0,1,5,4),(1,2,6,5),(2,3,7,6),(3,0,4,7)],mat)

    def extrusion(self, outline, front, back, mat):
        # outline is counterclockwise in the X/Z plane.
        n = len(outline)
        points = [(x,y,z) for y in (front,back) for x,z in outline]
        faces = [tuple(range(n)),tuple(reversed(range(n,2*n)))]
        faces += [(i,i+n,(i+1)%n+n,(i+1)%n) for i in range(n)]
        self.solid(points,faces,mat)

    def finish(self,name,skin=False):
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata([tuple(a*100 for a in v) for v in self.vertices],[],self.faces)
        mesh.update()
        obj = bpy.data.objects.new(name,mesh)
        scene.collection.objects.link(obj)
        slots = list(dict.fromkeys(self.shades))
        for mat in slots:
            mesh.materials.append(materials[mat])
        uv = mesh.uv_layers.new(name='SurfaceUV')
        for face,mat in zip(mesh.polygons,self.shades):
            face.material_index = slots.index(mat)
            n = face.normal
            for i in face.loop_indices:
                x,y,z = self.vertices[mesh.loops[i].vertex_index]
                if abs(n.z)>.65:
                    a,b = x,y
                elif abs(n.x)>abs(n.y):
                    a,b = y,z
                else:
                    a,b = x,z
                uv.data[i].uv = (a/3.2,b/3.2)
        if skin:
            for name,ids in self.weights.items():
                obj.vertex_groups.new(name=name).add(ids,1,'REPLACE')
        # Keep the low-poly silhouette and catch light on cut edges.
        bevel = obj.modifiers.new('Worn edges','BEVEL')
        bevel.width = 2.2
        bevel.segments = 1
        bevel.harden_normals = True
        bpy.context.view_layer.objects.active = obj
        bpy.ops.object.modifier_apply(modifier=bevel.name)
        return obj


def trim(m,w,d,z):
    m.block(0,0,z,w,d,.18,'Limestone')
    m.block(0,0,z+.18,w-.16,d-.16,.18,'Ochre')
    for s in (-1,1):
        for i in range(10):
            # Paired painted dashes recall a simple terracotta running frieze.
            m.block(-4.5+i,s*(d/2-.078),z+.21,.34,.026,.08,'Limestone')


def parapet(m, axis, offset, z, tower=False):
    for i in range(10):
        p = -4.5+i
        if tower and abs(p)<1.01:
            continue
        def put(h,span,thick,rise,mat,taper=0):
            if axis=='x':
                m.block(p,offset,z+h,span,thick,rise,mat,taper)
            else:
                m.block(offset,p,z+h,thick,span,rise,mat,taper)
        if axis=='y' and abs(p)>4:
            continue
        put(0,.997,.46,.54,'Ashlar')
        put(.54,.997,.48,.12,'Limestone')
        put(.65,.66,.46,.60,'Ashlar',.022)
        put(1.25,.68,.49,.10,'Limestone',.02)


def base(m,d,h):
    m.block(0,0,0,10,d,.34,'Limestone',.085)
    m.block(0,0,.33,9.78,d-.22,h-.73)
    trim(m,10,d,h-.40)
    m.block(0,0,h-.06,10,d,.06,'Paving')


def stair_wall():
    m=Part()
    # Level landings match the adjacent decks exactly; each tread is 0.5 m deep.
    for i in range(20):
        x=-4.75+.5*i
        h=4.8+.15*min(16,max(0,i-1))
        m.block(x,0,0,.5,3.12,h-.10,'Ashlar')
        m.block(x,0,h-.10,.5,3.2,.10,'Paving')
        m.block(x,-1.35,h,.5,.46,.54,'Ashlar')
        m.block(x,-1.35,h+.54,.50,.49,.12,'Limestone')
        if i%2==0:
            m.block(x,-1.35,h+.66,.48,.46,.57,'Ashlar',.022)
            m.block(x,-1.35,h+1.23,.49,.49,.10,'Limestone')
    return m


def piers(m,d,h):
    for x in (-4.60,0,4.60):
        for s in (-1,1):
            m.block(x,s*(d/2-.19),.36,.63,.36,h-.88,'Ashlar',.044)
            m.block(x,s*(d/2-.20),h-.71,.78,.39,.27,'Limestone')


def wall(h,d,both=False,extension=False):
    m=Part()
    base(m,d,h)
    piers(m,d,h)
    if not extension:
        parapet(m,'x',-d/2+.25,h)
        if both:
            parapet(m,'x',d/2-.25,h)
    return m


def corners(m, h):
    for sx in (-1,1):
        for sy in (-1,1):
            for i in range(int((h-.5)/.5)):
                w,d = ((.96,.6) if i%2 else (.6,.96))
                m.block(sx*(5-w/2),sy*(5-d/2),.34+i*.50,w,d,.48,'Limestone')


def tower(h,extension=False):
    m=Part()
    base(m,10,h)
    corners(m,h)
    if not extension:
        for s in (-1,1):
            parapet(m,'x',s*4.75,h,True)
            parapet(m,'y',s*4.75,h,True)
        # Recessed-looking narrow vents with cut stone lintels.
        for s in (-1,1):
            for x in (-2.15,0,2.15):
                m.block(x,s*4.90,h-1.96,.16,.03,.87,'Iron')
                m.block(x,s*4.91,h-1.08,.56,.11,.14,'Limestone')
    return m


def arch_ring(m,r,z,y,side):
    for i in range(13):
        a,b = math.pi*i/13+.012, math.pi*(i+1)/13-.012
        outer=r+(.52 if i==6 else .38)
        outline=[(rr*math.cos(t), z+rr*math.sin(t)) for rr,t in ((r,a),(outer,a),(outer,b),(r,b))]
        end = y+side*.19
        m.extrusion(outline,min(y,end),max(y,end),'Limestone')


def bridge():
    m=Part()
    # Walking surface joins the low wall at both grid edges. A vaulted underside
    # leaves the middle span open below the deck.
    for i in range(16):
        a,b=math.pi*(i+1)/16,math.pi*i/16
        xa,xb=4.05*math.cos(a),4.05*math.cos(b)
        za,zb=.58+3.45*math.sin(a),.58+3.45*math.sin(b)
        m.extrusion([(xa,za),(xb,zb),(xb,4.59),(xa,4.59)],-1.52,1.52,'Ashlar')
        for s in (-1,1):
            ring=[(4.05*math.cos(t),.58+3.45*math.sin(t)) for t in (b,a)]
            ring += [(4.34*math.cos(t),.58+3.72*math.sin(t)) for t in (a,b)]
            m.extrusion(list(reversed(ring)),min(1.52*s,1.66*s),max(1.52*s,1.66*s),'Limestone')
    for s in (-1,1):
        m.block(s*4.525,0,0,.95,3.04,4.59)
    m.block(0,0,4.59,10,3.4,.21,'Paving')
    for s in (-1,1):
        for i in range(10):
            m.block(i-4.5,s*1.52,4.8,.996,.32,.55,'Ashlar')
            m.block(i-4.5,s*1.52,5.35,.996,.36,.13,'Limestone')
    return m


GATE_Y=-4.80
pivots={'Frame':(0,0,0),'Bridge':(0,GATE_Y,.12),'Grille':(0,-3.85,0),
        'DoorL':(-1.80,3.65,0),'DoorR':(1.80,3.65,0)}

def gatehouse():
    m=Part()
    r,spring,h=1.86,2.05,7.2
    for side in (-1,1):
        w=5-r
        m.block(side*(r+w/2),0,0,w,9.58,h-.38)
        for y in (-4.68,4.68):
            for j in range(4):
                m.block(side*(r+.18),y,j*.505,.36,.55,.49,'Limestone')
    # Barrel vault and spandrels; the doorway is a through-opening.
    for i in range(16):
        a,b=math.pi*(i+1)/16,math.pi*i/16
        xa,xb=r*math.cos(a),r*math.cos(b)
        m.extrusion([(xa,spring+r*math.sin(a)),(xb,spring+r*math.sin(b)),(xb,h-.38),(xa,h-.38)],
                    -4.79,4.79,'Ashlar')
    for s in (-1,1):
        arch_ring(m,r,spring,s*4.79,s)
    corners(m,h)
    trim(m,10,10,h-.4)
    m.block(0,0,h-.06,10,10,.06,'Paving')
    for s in (-1,1):
        m.block(s*3.35,-4.80,3.54,.18,.04,1.08,'Iron')
        m.block(s*3.35,-4.86,4.62,.65,.16,.17,'Limestone')
    m.block(0,-4.83,4.62,2.1,.19,.57,'Ochre')
    m.block(0,-4.87,5.19,2.30,.22,.13,'Limestone')
    for i in range(5):
        cx=(i-2)*.35
        m.extrusion([(cx,4.74),(cx+.13,4.92),(cx,5.10),(cx-.13,4.92)],-4.95,-4.89,'Limestone')
    # The raised grille slides into a capped stone pocket above the gate.
    m.block(0,-3.85,h,4.14,.65,.88,'Ashlar')
    m.block(0,-3.85,h+.88,4.30,.82,.16,'Limestone')
    for s in (-1,1):
        parapet(m,'x',s*4.75,h,True)
        parapet(m,'y',s*4.75,h,True)
    # Individual planks and strapwork belong to their rigid moving part.
    m.bone='Bridge'
    for i in range(14):
        m.block(0,GATE_Y-.15-i*.28,.12,3.70,.266,.17,'Cedar')
    for x in (-1.48,1.48):
        m.block(x,GATE_Y-1.96,.055,.14,3.90,.09,'Iron')
    for side,name in ((-1,'DoorL'),(1,'DoorR')):
        m.bone=name
        for i in range(6):
            x=side*(.152+.299*i)
            z=spring+math.sqrt(max(0,r*r-(abs(x)+.15)**2))-.08
            m.block(x,3.65,.03,.286,.15,z,'Cedar')
        for z in (.47,1.48,2.35):
            m.block(side*.9,3.55,z,1.76,.08,.105,'Iron')
    m.bone='Grille'
    for i in range(9):
        x=(i-4)*.41
        m.block(x,-3.85,.19,.075,.09,3.67,'Iron')
        m.extrusion([(x,.025),(x+.038,.20),(x-.038,.20)],-3.90,-3.80,'Iron')
    for z in (.55,1.32,2.1,2.9,3.68):
        m.block(0,-3.85,z,3.60,.105,.08,'Iron')
    return m


def export(name,objects,animated=False):
    bpy.ops.object.select_all(action='DESELECT')
    for obj in objects:
        obj.select_set(True)
    bpy.context.view_layer.objects.active=objects[-1]
    bpy.ops.export_scene.fbx(filepath=str(MODELS/(name+'.fbx')),use_selection=True,
        axis_forward='-Y',axis_up='Z',apply_unit_scale=True,apply_scale_options='FBX_SCALE_UNITS',
        add_leaf_bones=False,mesh_smooth_type='FACE',bake_anim=animated,
        bake_anim_use_nla_strips=False,bake_anim_use_all_actions=False,
        bake_anim_simplify_factor=0,path_mode='STRIP')


def rig_gate(obj):
    arm=bpy.data.armatures.new('GateMechanism')
    rig=bpy.data.objects.new('GateRig',arm)
    scene.collection.objects.link(rig)
    bpy.context.view_layer.objects.active=rig
    bpy.ops.object.mode_set(mode='EDIT')
    for name,p in pivots.items():
        bone=arm.edit_bones.new(name)
        bone.head=Vector(p)*100
        bone.tail=bone.head+Vector((0,35,0))
        if name!='Frame':
            bone.parent=arm.edit_bones['Frame']
    bpy.ops.object.mode_set(mode='OBJECT')
    obj.parent=rig
    mod=obj.modifiers.new('Gate mechanisms','ARMATURE')
    mod.object=rig
    rig.animation_data_create()
    actions={}
    poses=[(1,0,0,0),(23,1,.05,0),(43,1,1,.18),(61,1,1,1)]
    for label in ('GateOpen','GateClose','GateCycle'):
        action=bpy.data.actions.new(label)
        action.use_fake_user=True
        actions[label]=action
        rig.animation_data.action=action
        keys=poses if label=='GateOpen' else [(62-f,b,g,d) for f,b,g,d in reversed(poses)]
        if label=='GateCycle':
            keys=poses+[(153-f,b,g,d) for f,b,g,d in reversed(poses)]
        for f,bridge_amount,grille,doors in keys:
            for name in ('Bridge','DoorL','DoorR'):
                bone=rig.pose.bones[name]
                bone.rotation_mode='XYZ'
                bone.rotation_euler.x=math.radians(-90*(1-bridge_amount)) if name=='Bridge' else 0
                bone.rotation_euler.z=math.radians((92 if name=='DoorR' else -92)*doors) if name!='Bridge' else 0
                bone.keyframe_insert(data_path='rotation_euler',frame=f,group=name)
            bone=rig.pose.bones['Grille']
            bone.location.z=405*grille
            bone.keyframe_insert(data_path='location',frame=f,group='Grille')
        scene.frame_start=1
        scene.frame_end=max(k[0] for k in keys)
        scene.frame_set(1)
        export(label,[obj,rig],True)
    rig.animation_data.action=actions['GateCycle']
    scene.frame_end=152
    scene.frame_set(1)
    return rig

parts={'FortWall':wall(4.8,3.2),'FortWallHigh':wall(7.2,3.2),
       'FortWallLift':wall(2.4,3.2,extension=True),'FortWallDouble':wall(4.8,10,True),
       'FortTower':tower(4.8),'FortTowerHigh':tower(7.2),'FortTowerLift':tower(2.4,True),
       'FortWalkBridge':bridge(),'FortWallStair':stair_wall()}
library={}
for name,part in parts.items():
    obj=part.finish(name)
    library[name]=obj
    export(name,[obj])
gate=gatehouse().finish('FortGatehouse',True)
# Bind pose is deliberately the lowered bridge with the other parts closed.
rig=rig_gate(gate)
export('FortGatehouse',[gate,rig],False)
# Keep the saved modelling library easy to inspect and all source mesh origins local in FBX.
for i,obj in enumerate(library.values()):
    obj.location=((i%4-1.5)*1440,(i//4)*1540,0)
rig.location=(0,-1850,0)
scene.frame_set(1)
bpy.ops.object.select_all(action='DESELECT')
rig.select_set(True)
bpy.context.view_layer.objects.active=rig
scene.name='Fortress Modules'
for area in bpy.context.screen.areas:
    if area.type=='VIEW_3D':
        view=area.spaces.active
        view.clip_end=80000
        view.region_3d.view_distance=6100
        view.region_3d.view_location=(0,0,320)
        view.region_3d.view_rotation=Vector((.45,-1,.64)).to_track_quat('Z','Y')
        view.shading.color_type='MATERIAL'
bpy.context.preferences.filepaths.save_version=0
bpy.ops.wm.save_as_mainfile(filepath=str(ROOT/'AntiqueFortress.blend'),compress=True)
print('FORTRESS_BUILT', list(library), list(pivots))

