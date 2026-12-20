"""Blender 3.0+. Author in metres, export in centimetres for the Unreal FBX importer."""
import argparse
import math
from pathlib import Path
import sys

import bpy
from mathutils import Vector

sys.path.insert(0,str(Path(__file__).resolve().parent))
from court_layout import TOWER_FACES
import bridge_parts
import siege_props
import gatecourt

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--bridges-only', action='store_true',
                    help='Add the four Oberstadt meshes to the saved fortress library and export only their FBXs.')
parser.add_argument('--output-dir', type=Path, default=ROOT)
options = parser.parse_args(sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else [])
OUTPUT = options.output_dir.resolve()
MODELS = OUTPUT/'Models'
MODELS.mkdir(parents=True, exist_ok=True)
if options.bridges_only:
    bpy.ops.wm.open_mainfile(filepath=str(ROOT/'AntiqueFortress.blend'))
else:
    bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
materials = bpy.data.materials


def setup_materials():
    for name in ('Ashlar','Limestone','Paving','Cedar','Iron','Hide','Pelt','Ochre'):
        mat = materials.new(name)
        mat.diffuse_color = {'Ashlar':(.32,.26,.18,1),'Limestone':(.48,.40,.29,1),'Paving':(.36,.31,.24,1),
                             'Pelt':(.35,.25,.18,1),'Hide':(.32,.11,.06,1),'Cedar':(.21,.105,.05,1),'Iron':(.07,.08,.08,1),'Ochre':(.31,.055,.024,1)}[name]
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
        self.grains = {}
        self.bone = 'Frame'

    def solid(self, points, faces, mat, grain=None):
        start = len(self.vertices)
        if grain is not None:
            phase = (start*.0637) % 1
            self.grains.update((i, (*grain, phase)) for i in range(len(self.faces), len(self.faces)+len(faces)))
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

    def finish(self,name,skin=False,bevel_width=2.2):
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
            grain = self.grains.get(face.index)
            if grain is not None:
                u,v,along,phase = grain
                across = u if abs(n.dot(v)) > abs(n.dot(u)) else v
                if abs(n.dot(along)) > .84:
                    across,along = u,v
            for i in face.loop_indices:
                x,y,z = self.vertices[mesh.loops[i].vertex_index]
                if grain is not None:
                    p = Vector((x,y,z))
                    a,b = p.dot(across)+phase*3.2,p.dot(along)
                elif abs(n.z)>.65:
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
        bevel.width = bevel_width
        bevel.segments = 1
        bpy.context.view_layer.objects.active = obj
        bpy.ops.object.modifier_apply(modifier=bevel.name)
        return obj


CELL = 5.0
WALL_DEPTH = 1.6
CROWN = 5.86


def trim(m,w,d,z):
    m.block(0,0,z,w,d,.10,'Limestone')
    m.block(0,0,z+.10,w-.05,d-.05,.14,'Ochre')
    for side in (-1,1):
        for i in range(5):
            m.block((i-2)*w/5,side*(d/2-.022),z+.145,.21,.014,.046,'Limestone')


def parapet(m, axis, offset, z, length, corner_return=False):
    # Corner merlons belong to the X sides. The return fills only between them.
    thick=.29
    pitch=(length-thick)/6
    rail=length-2*thick if corner_return else length
    def put(p,h,span,depth,rise,material,taper=0):
        if axis=='x':
            m.block(p,offset,z+h,span,depth,rise,material,taper)
        else:
            m.block(offset,p,z+h,depth,span,rise,material,taper)
    put(0,0,rail,thick,.44,'Ashlar')
    put(0,.44,rail,thick,.085,'Limestone')
    # Wall ends meet a neighbour on the grid, so give each end a half-merlon.
    centers=range(-2,3) if corner_return else range(-3,4)
    for i in centers:
        width=.29 if abs(i)==3 else pitch*.55
        put(i*pitch,.525,width,thick,.46,'Ashlar')
        put(i*pitch,.985,width,thick,.07,'Limestone',.012)


def base(m,d,h):
    m.block(0,0,0,CELL,d,.20,'Limestone',.035)
    m.block(0,0,.20,CELL,d-.07,h-.50)
    trim(m,CELL,d,h-.30)
    m.block(0,0,h-.06,CELL,d,.06,'Paving')


def stair_wall():
    m=Part()
    heights=[4.8+.15*min(16,max(0,i-1)) for i in range(20)]
    outline=[(-2.5,0),(2.5,0)]
    for i in reversed(range(20)):
        left=-2.5+.25*i
        outline.extend([(left+.25,heights[i]-.08),(left,heights[i]-.08)])
    # Merge collinear tread vertices before beveling the continuous stair body.
    contour=[]
    for point in outline:
        if contour and point==contour[-1]:
            continue
        if len(contour)>1 and contour[-2][1]==contour[-1][1]==point[1]:
            contour.pop()
        contour.append(point)
    m.extrusion(contour,-.79,.79,'Ashlar')
    for i,h in enumerate(heights):
        x=-2.375+.25*i
        m.block(x,0,h-.08,.25,WALL_DEPTH,.08,'Paving')
        m.block(x,-.655,h,.25,.29,.525)
        if i%3 in (0,1):
            m.block(x,-.655,h+.525,.25,.29,.46)
            m.block(x,-.655,h+.985,.25,.29,.07,'Limestone')
    return m


def wall(h,d,both=False,extension=False):
    m=Part()
    base(m,d,h)
    if not extension:
        parapet(m,'x',-d/2+.145,h,CELL)
        if both:
            parapet(m,'x',d/2-.145,h,CELL)
    return m


def corners(m, h):
    # Keep the inner ends embedded, but project beyond the paving and plinth face.
    relief = .018
    for sx in (-1,1):
        for sy in (-1,1):
            for i in range(int((h-.2)/.42)):
                w,d = ((.56,.31) if i%2 else (.31,.56))
                m.block(sx*(2.5+(relief-w)/2),sy*(2.5+(relief-d)/2),.20+i*.42,
                        w+relief,d+relief,.405,'Limestone')


def crown(m,h):
    # A sloping masonry course bears the whole projecting roof and battlement.
    m.block(0,0,h-.70,5,5,.51,'Ashlar',-(CROWN-5)/2)
    trim(m,CROWN,CROWN,h-.19)
    m.block(0,0,h+.05,CROWN,CROWN,.05,'Paving')
    for side in (-1,1):
        parapet(m,'x',side*(CROWN-.29)/2,h+.10,CROWN)
        parapet(m,'y',side*(CROWN-.29)/2,h+.10,CROWN,True)


def tower(h,extension=False,faces=()):
    m=Part()
    if extension:
        base(m,CELL,h)
        corners(m,h)
        return m
    landing=h-2.4
    m.block(0,0,0,CELL,CELL,.20,'Limestone',.035)
    m.block(0,0,.20,4.92,4.92,landing-.26)
    m.block(0,0,landing-.06,CELL,CELL,.06,'Paving')
    corners(m,h-.70)
    # Build full masonry on any side without an adjoining walk.
    # Vault headers follow the arch; the sloped cornice is hollow over each doorway.
    r=.55
    spring=landing+1.36
    for axis in (0,1):
        for side in (-1,1):
            direction=(1 if side>0 else 3) if axis==0 else (0 if side>0 else 2)
            if direction not in faces:
                x,y=(0,side*2.33) if axis==0 else (side*2.33,0)
                m.block(x,y,landing,4.92 if axis==0 else .26,.26 if axis==0 else 4.92,h-.42-landing)
                continue
            for sign in (-1,1):
                along=sign*(2.46+r)/2
                width=2.46-r
                x,y=(along,side*2.33) if axis==0 else (side*2.33,along)
                m.block(x,y,landing,width if axis==0 else .26,.26 if axis==0 else width,h-.42-landing)
            # A semicircular dressed-stone doorway, visible below the overhang.
            for i in range(12):
                a,b=math.pi*i/12,math.pi*(i+1)/12
                x1,x2=r*math.cos(b),r*math.cos(a)
                z1,z2=spring+r*math.sin(b),spring+r*math.sin(a)
                outline=[(x1,z1),(x2,z2),(x2,h-.39),(x1,h-.39)]
                cut=Part()
                cut.extrusion(outline,2.20,2.46,'Limestone')
                pts=[(x,side*y,z) if axis==0 else (side*y,x,z) for x,y,z in cut.vertices]
                oriented=cut.faces if (axis==0)==(side==1) else [tuple(reversed(f)) for f in cut.faces]
                m.solid(pts,oriented,'Limestone')
    crown(m,h+.28)
    return m


def arch_ring(m,r,z,y,side):
    for i in range(13):
        a,b = math.pi*i/13+.012, math.pi*(i+1)/13-.012
        outer=r+(.52 if i==6 else .38)
        outline=[(rr*math.cos(t), z+rr*math.sin(t)) for rr,t in ((r,a),(outer,a),(outer,b),(r,b))]
        end = y+side*.19
        m.extrusion(outline,min(y,end),max(y,end),'Limestone')


def bridge(lift=0):
    m=Part()
    # Raise the same vault and coping to match the high wall, with longer piers.
    crown_z = 4.59 + lift
    walk_z = 4.8 + lift
    spring_z = .58 + lift
    for i in range(16):
        a,b=math.pi*(i+1)/16,math.pi*i/16
        xa,xb=4.05*math.cos(a),4.05*math.cos(b)
        za,zb=spring_z+3.45*math.sin(a),spring_z+3.45*math.sin(b)
        m.extrusion([(xa,za),(xb,zb),(xb,crown_z),(xa,crown_z)],-1.52,1.52,'Ashlar')
        for s in (-1,1):
            ring=[(4.05*math.cos(t),spring_z+3.45*math.sin(t)) for t in (b,a)]
            ring += [(4.34*math.cos(t),spring_z+3.72*math.sin(t)) for t in (a,b)]
            m.extrusion(list(reversed(ring)),min(1.52*s,1.66*s),max(1.52*s,1.66*s),'Limestone')
    for s in (-1,1):
        m.block(s*4.525,0,0,.95,3.04,crown_z)
    m.block(0,0,crown_z,10,3.4,.21,'Paving')
    for s in (-1,1):
        for i in range(10):
            m.block(i-4.5,s*1.52,walk_z,.996,.32,.55,'Ashlar')
            m.block(i-4.5,s*1.52,5.35+lift,.996,.36,.13,'Limestone')
    # Compress the span and pier depth onto the five-metre grid before UV projection.
    m.vertices=[(x*.5,y*.5,z) for x,y,z in m.vertices]
    for side in (-1,1):
        m.block(side*2.2625,0,0,.475,1.70,.14,'Limestone')
    return m


GATE_Y=-2.82
GRILLE_Y=-1.52
DOOR_Y=1.42
pivots={'Frame':(0,0,0),'Bridge':(0,GATE_Y,.12),'Grille':(0,GRILLE_Y,0),
        'DoorL':(-1.27,DOOR_Y,0),'DoorR':(1.27,DOOR_Y,0)}


def gatehouse():
    m=Part()
    r,spring,h=1.46,2.02,7.65
    jamb_relief=.018
    for side in (-1,1):
        w=2.5-r
        m.block(side*(r+w/2),0,0,w,4.80,h-.70)
        for y in (-2.35,2.35):
            for j in range(4):
                # Project into the opening so the dressed face clears the pier.
                m.block(side*(r+.10-jamb_relief/2),y,j*.505,.20+jamb_relief,.27,.49,'Limestone')
    # Split the vault at the grille track so the teeth have a real pocket to enter.
    arch=[(r*math.cos(math.pi*i/16),spring+r*math.sin(math.pi*i/16)) for i in range(16,-1,-1)]
    spandrel=arch+[(r,h-.70),(-r,h-.70)]
    for front,back in ((-2.40,GRILLE_Y-.095),(GRILLE_Y+.095,-.10),(1.60,2.40)):
        m.extrusion(spandrel,front,back,'Ashlar')
    # Flat soffit inside the chamber clears the tall inner tips of the swinging leaves.
    soffit=spring+r+.03
    m.block(0,.75,soffit,2*r,1.70,h-.70-soffit,'Ashlar')
    for side in (-1,1):
        arch_ring(m,r,spring,side*2.40,side)
    corners(m,h-.70)
    crown(m,h)
    m.block(0,-2.42,4.36,1.46,.14,.38,'Ochre')
    for i in range(5):
        cx=(i-2)*.24
        m.extrusion([(cx,4.43),(cx+.085,4.55),(cx,4.67),(cx-.085,4.55)],-2.51,-2.48,'Limestone')
    # The small threshold spans the setback below the deck, behind the pivot.
    m.block(0,-2.53,0,2.68,.54,.105,'Limestone')
    for side in (-1,1):
        m.block(side*1.50,-2.61,0,.16,.60,.21,'Iron')
        # Exposed hinge ends are carried by the cheeks outside the swinging leaf.
        points=[(side*1.50+dx,GATE_Y+.076*math.cos(i*math.tau/12),.12+.076*math.sin(i*math.tau/12))
                for dx in (-.105,.105) for i in range(12)]
        ends=[tuple(reversed(range(12))),tuple(range(12,24))]
        sides=[(i,(i+1)%12,12+(i+1)%12,12+i) for i in range(12)]
        m.solid(points,ends+sides,'Iron')
    return moving_gate(m,r,spring)


def moving_gate(m,r,spring):
    m.bone='Bridge'
    for i in range(13):
        m.block(0,GATE_Y-.15-i*.272,.12,2.78,.26,.15,'Cedar')
    for x in (-1.10,1.10):
        m.block(x,GATE_Y-1.77,.065,.105,3.46,.08,'Iron')
    for side,name in ((-1,'DoorL'),(1,'DoorR')):
        m.bone=name
        for i in range(6):
            x=side*(.111+.211*i)
            z=spring+math.sqrt(r*r-(abs(x)+.106)**2)-.09
            m.block(x,DOOR_Y,.03,.203,.11,z,'Cedar')
        for z in (.47,1.46,2.28):
            m.block(side*.64,DOOR_Y-.073,z,1.24,.05,.09,'Iron')
    m.bone='Grille'
    for i in range(9):
        x=(i-4)*.303
        top=spring+math.sqrt(r*r-x*x)-.12
        m.block(x,GRILLE_Y,.18,.065,.08,top-.18,'Iron')
        m.extrusion([(x,.025),(x+.0325,.18),(x-.0325,.18)],GRILLE_Y-.04,GRILLE_Y+.04,'Iron')
    for z in (.55,1.28,2.03,2.70):
        m.block(0,GRILLE_Y,z,2.54,.10,.075,'Iron')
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
            bone.location.z=354*grille
            bone.keyframe_insert(data_path='location',frame=f,group='Grille')
        scene.frame_start=1
        scene.frame_end=max(k[0] for k in keys)
        scene.frame_set(1)
        export(label,[obj,rig],True)
    rig.animation_data.action=actions['GateCycle']
    scene.frame_end=152
    scene.frame_set(1)
    return rig

def build_library():
    scene.unit_settings.system = 'METRIC'
    scene.unit_settings.scale_length = .01
    scene.render.fps = 24
    setup_materials()
    parts={'FortWall':wall(4.8,WALL_DEPTH),'FortWallHigh':wall(7.2,WALL_DEPTH),
           'FortWallLift':wall(2.4,WALL_DEPTH,extension=True),'FortWallDouble':wall(4.8,CELL,True),
           'FortTowerLift':tower(2.4,True),
           'FortWalkBridge':bridge(),'FortWallStair':stair_wall()}
    for label,height in (('FortTower',7.2),('FortTowerHigh',9.6)):
        for suffix,faces in TOWER_FACES.items():
            parts[label+suffix]=tower(height,faces=faces)
    parts.update(FortSiegeTower=siege_props.siege_tower(Part()),FortRam=siege_props.ram(Part()),
                 FortLadder=siege_props.ladder(Part()))
    parts.update(FortGateBent=gatecourt.bent_gate(Part()),FortWallPlain=wall(4.8,WALL_DEPTH,extension=True),
                 FortStairStone=gatecourt.stairs(Part(),False),FortStairWood=gatecourt.stairs(Part(),True))
    for i,(name,part) in enumerate(parts.items()):
        obj=part.finish(name)
        export(name,[obj])
        obj.location=((i%4-1.5)*1440,(i//4)*1540,0)
    gate=gatehouse().finish('FortGatehouse',True)
    # Bind pose is deliberately the lowered bridge with the other parts closed.
    rig=rig_gate(gate)
    export('FortGatehouse',[gate,rig],False)
    # The bent gate supplies its own masonry. Only mount the working leaves, grille and bridge.
    mechanism=moving_gate(Part(),1.46,2.02).finish('FortGateMechanism',True)
    mechanism.parent=rig
    mechanism.modifiers.new('Gate mechanisms','ARMATURE').object=rig
    export('FortGateMechanism',[mechanism,rig],False)
    mechanism.hide_render=True
    mechanism.hide_set(True)
    rig.location=(0,-1850,0)
    scene.frame_set(1)
    scene.name='Fortress Modules'
    for area in bpy.context.screen.areas:
        if area.type=='VIEW_3D':
            view=area.spaces.active
            view.clip_end=80000
            view.region_3d.view_distance=6100
            view.region_3d.view_location=(0,0,320)
            view.region_3d.view_rotation=Vector((.45,-1,.64)).to_track_quat('Z','Y')
            view.shading.color_type='MATERIAL'


def build_oberstadt():
    parts = {
        'FortGateBridgeSpan': (bridge_parts.deck(Part(), 2.5), .7),
        'FortGateBridgeBank': (bridge_parts.deck(Part(), 1.25, -.32), .7),
        'FortGateBridgeTrestle': (bridge_parts.trestle(Part()), 1.2),
        'FortWalkBridgeHigh': (bridge(2.4), 2.2),
    }
    collection = bpy.data.collections.get('Oberstadt Bridges')
    if collection is None:
        collection = bpy.data.collections.new('Oberstadt Bridges')
        scene.collection.children.link(collection)
    # Export at local zero before moving the editable meshes into the library row.
    row_y = max(obj.location.y for obj in scene.objects if obj.name not in parts) + 1540
    for i, (name, (part, bevel_width)) in enumerate(parts.items()):
        previous = bpy.data.objects.get(name)
        if previous is not None:
            data = previous.data
            bpy.data.objects.remove(previous, do_unlink=True)
            if data.users == 0:
                bpy.data.meshes.remove(data)
        obj = part.finish(name, bevel_width=bevel_width)
        export(name, [obj])
        collection.objects.link(obj)
        scene.collection.objects.unlink(obj)
        obj.location = ((i-1.5)*1440, row_y, 0)
    return list(parts)


if not options.bridges_only:
    build_library()
names = build_oberstadt()
bpy.ops.object.select_all(action='DESELECT')
rig = bpy.data.objects['GateRig']
rig.select_set(True)
bpy.context.view_layer.objects.active = rig
bpy.context.preferences.filepaths.save_version=0
bpy.ops.wm.save_as_mainfile(filepath=str(OUTPUT/'AntiqueFortress.blend'),compress=True)
print('FORTRESS_BUILT', names)

