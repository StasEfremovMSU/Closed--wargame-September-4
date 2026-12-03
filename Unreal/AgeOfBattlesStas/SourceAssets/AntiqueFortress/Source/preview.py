"""Run with AntiqueFortress.blend open. Render assembled modules with the game's shared scale figure."""
from pathlib import Path
import math
import os
import bpy
from mathutils import Vector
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


for name,x,y,yaw in (
    ('FortTower',-20,0,0),('FortWall',-10,0,0),('FortWallDouble',10,0,0),
    ('FortTower',20,0,0),('FortWalkBridge',20,10,90),('FortTower',20,20,0),
    ('FortWallHigh',-10,20,0),('FortTowerHigh',-20,20,0),('FortWallStair',0,20,180)):
    place(bpy.data.objects[name],(x,y,0),yaw)
rig=place(bpy.data.objects['GateRig'],(0,0,0))
mesh=place(bpy.data.objects['FortGatehouse'],(0,0,0))
mesh.parent=rig
mesh.modifiers.get('Gate mechanisms').object=rig
for xbase,rows in ((-10,[0]),(10,[-2,0,2])):
    for y in rows:
        for i,x in enumerate((-4,-2,0,2,4)):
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

camera((33,-69,47),(0,7,2.65),66,1408,864)
render(OUT/'Courtyard.png',61)
camera((25,-18,24),(10,0,4.4),16.7,1000,720)
render(OUT/'DoubleWall.png',61)
# The moving parts share a single rig. Tint strips and the gate vault stay stationary.
camera((10,-27,11),(0,-2.5,3.8),14.7,576,432)
scene.cycles.samples=6
frames=Path(os.environ.get('AOB_FORT_FRAMES',str(OUT/'frames')))
frames.mkdir(parents=True,exist_ok=True)
for f in range(1,62,3):
    render(frames/f'{f:03d}.png',f)

