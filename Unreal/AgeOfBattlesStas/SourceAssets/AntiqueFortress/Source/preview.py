"""Run with AntiqueFortress.blend open. Render assembled modules with the game's shared scale figure."""
from pathlib import Path
import math
import os
import bpy
from mathutils import Vector
import sys
sys.path.insert(0,str(Path(__file__).resolve().parent))
from court_layout import COURT, PROPS, ASSEMBLY, fit_towers

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'Previews'
OUT.mkdir(exist_ok=True)
original=bpy.context.scene
scene=bpy.data.scenes.new('Courtyard')
bpy.context.window.scene=scene
scene.unit_settings.system='METRIC'
scene.unit_settings.scale_length=.01
scene.render.fps=24
source=Path(os.environ.get('AOB_SCENERY_BLEND',str(ROOT.parent/'BattleScenery'/'FieldScenery.blend')))
with bpy.data.libraries.load(str(source)) as (src,dst):
    dst.objects=['ScaleFigure']
figure=dst.objects[0]
figure_height=(max(v.co.z for v in figure.data.vertices)-min(v.co.z for v in figure.data.vertices))
assert 1.65<figure_height<1.90, figure_height


def place(source,xyz,yaw=0,scale=1):
    actor=source.copy()
    scene.collection.objects.link(actor)
    actor.location=Vector(xyz)*100
    actor.rotation_euler=(0,0,math.radians(yaw))
    actor.scale=(scale,scale,scale)
    return actor


for name,x,y,yaw in (*fit_towers(COURT),*PROPS):
    place(bpy.data.objects[name],(x,y,0),yaw)
rig=place(bpy.data.objects['GateRig'],(0,0,0))
mesh=place(bpy.data.objects['FortGatehouse'],(0,0,0))
mesh.parent=rig
mesh.modifiers.get('Gate mechanisms').object=rig
for xbase,rows in ((-5,[.12]),(5,[-1.2,0,1.2])):
    for y in rows:
        for i,x in enumerate((-1.8,-.6,.6,1.8)):
            place(figure,(xbase+x,y,4.8),((i*3)%11)-5,100)

bpy.ops.mesh.primitive_plane_add(size=200000)
ground=bpy.context.object
ground.location.z=-.8
mat=bpy.data.materials.new('Courtyard earth')
mat.use_nodes=True
nodes=mat.node_tree.nodes
link=mat.node_tree.links.new
noise=nodes.new('ShaderNodeTexNoise')
noise.inputs['Scale'].default_value=.002
noise.inputs['Detail'].default_value=5
tex=nodes.new('ShaderNodeTexCoord')
link(tex.outputs['Object'],noise.inputs['Vector'])
ramp=nodes.new('ShaderNodeValToRGB')
ramp.color_ramp.elements[0].color=(.095,.075,.043,1)
ramp.color_ramp.elements[1].color=(.28,.25,.16,1)
link(noise.outputs['Fac'],ramp.inputs[0])
link(ramp.outputs[0],nodes['Principled BSDF'].inputs['Base Color'])
ground.data.materials.append(mat)
sky=bpy.data.worlds.new('Sky')
sky.use_nodes=True
sky.node_tree.nodes['Background'].inputs[0].default_value=(.72,.80,.92,1)
sky.node_tree.nodes['Background'].inputs[1].default_value=.47
scene.world=sky
bpy.ops.object.light_add(type='SUN')
sun=bpy.context.object
sun.rotation_euler=(math.radians(35),math.radians(-32),math.radians(-8))
sun.data.energy=3.0
sun.data.angle=math.radians(12)
bpy.ops.object.camera_add()
cam=bpy.context.object
scene.camera=cam
cam.data.type='ORTHO'
cam.data.clip_end=160000
scene.render.engine='CYCLES'
scene.cycles.samples=24
scene.cycles.use_denoising=True
scene.render.resolution_percentage=100
scene.render.image_settings.file_format='PNG'
scene.view_settings.view_transform='Filmic'

def camera(eye,look,span,w,h):
    cam.location=Vector(eye)*100
    cam.rotation_euler=(Vector(look)*100-cam.location).to_track_quat('-Z','Y').to_euler()
    cam.data.ortho_scale=span*100
    scene.render.resolution_x=w
    scene.render.resolution_y=h

def render(path,frame):
    scene.frame_set(frame)
    scene.render.filepath=str(path)
    bpy.ops.render.render(write_still=True)

display=Vector((78,0,0))
for name,x,y,yaw in ASSEMBLY:
    place(bpy.data.objects[name],display+Vector((x,y,0)),yaw)
for x,y,z in ((-2.5,-8,0),(1.4,.15,.06),(2.5,8,0),(-10,1.52,4.8),(10,4.35,3.52)):
    place(figure,display+Vector((x,y,z)),0,100)
camera(display+Vector((16,37,24)),display+Vector((0,1.2,3.35)),44,1440,840)
render(OUT/'GateCourt.png',61)
camera(display+Vector((-4,-16,28)),display+Vector((0,0,3)),23.7,1050,940)
render(OUT/'BentGate.png',61)
camera((22,-48,32),(0,2.75,4.4),44,1408,864)
render(OUT/'Courtyard.png',61)
camera((6.4,-12,21),(5,0,4.9),8.6,1000,720)
render(OUT/'DoubleWall.png',61)
# Show the three props side by side, with a matching game figure for scale.
display=Vector((42,-18,0))
for name,x,y,angle in (('FortSiegeTower',-4,1,-125),('FortRam',1,0,145),('FortLadder',4.2,1,-18)):
    place(bpy.data.objects[name],display+Vector((x,y,0)),angle)
place(figure,display+Vector((2.1,-2.8,0)),0,100)
camera(display+Vector((9,-22,13)),display+Vector((0,0,3.45)),17.4,1280,800)
render(OUT/'Siege.png',61)
# The moving parts share a single rig. Tint strips and the gate vault stay stationary.
camera((7,-21,9),(0,-1.7,4.25),10.7,576,432)
scene.cycles.samples=6
frames=Path(os.environ.get('AOB_FORT_FRAMES',str(OUT/'frames')))
frames.mkdir(parents=True,exist_ok=True)
for f in range(1,62,3):
    render(frames/f'{f:03d}.png',f)

