"""Run with the saved .blend open to refresh its three review images."""
from pathlib import Path
import bpy

root=Path(__file__).resolve().parents[1]
for scene_name, camera_names in (('PoltavaReview',('Officer','Overview')),('FieldShowcase',('Crossing',))):
    scene=bpy.data.scenes[scene_name]
    for name in camera_names:
        scene.camera=next(obj for obj in scene.objects if obj.type=='CAMERA' and obj.data.name==name)
        scene.render.resolution_percentage=85
        scene.render.filepath=str(root/'Previews'/('Blender'+name+'.png'))
        bpy.ops.render.render(scene=scene_name,write_still=True)
