"""Blender material nodes corresponding to the Unreal parent and its surface instances."""
import bpy
from contextlib import contextmanager
from surface_library import ROOT, TILES, SURFACES, specular_for

def install_surfaces():
    def packed(path, data=False):
        img=bpy.data.images.load(str(path),check_existing=True)
        if data: img.colorspace_settings.name='Non-Color'
        if not img.packed_file: img.pack()
        return img

    tint=packed(ROOT/'Models'/'T_FieldPalette.png')
    macro=packed(TILES/'T_Field_Macro.png',True)
    result={}
    for name,(_,_,_,macro_amount) in SURFACES.items():
        mat=bpy.data.materials.new('MI_Field_'+name)
        mat.use_nodes=True
        nodes=mat.node_tree.nodes
        link=mat.node_tree.links.new
        shader=nodes.get('Principled BSDF')
        shader.inputs['Specular'].default_value=specular_for(name)
        def coords(label):
            node=nodes.new('ShaderNodeUVMap')
            node.uv_map=label
            return node.outputs[0]
        def texture(img,uv,nearest=False):
            node=nodes.new('ShaderNodeTexImage')
            node.image=img
            if nearest: node.interpolation='Closest'
            link(uv,node.inputs['Vector'])
            return node.outputs['Color']
        def multiply(a,b,amount=1):
            node=nodes.new('ShaderNodeMixRGB')
            node.blend_type='MULTIPLY'
            node.inputs[0].default_value=amount
            link(a,node.inputs[1]); link(b,node.inputs[2])
            return node.outputs[0]
        uv=coords('SurfaceUV')
        colour=texture(packed(TILES/('T_Field_'+name+'_C.png')),uv)
        colour=multiply(colour,texture(tint,coords('FieldPalette'),True))
        if macro_amount:
            scale=nodes.new('ShaderNodeVectorMath')
            scale.operation='SCALE'
            scale.inputs['Scale'].default_value=.065
            link(uv,scale.inputs[0])
            colour=multiply(colour,texture(macro,scale.outputs[0]),macro_amount)
        link(colour,shader.inputs['Base Color'])
        norm=nodes.new('ShaderNodeNormalMap')
        norm.uv_map='SurfaceUV'
        link(texture(packed(TILES/('T_Field_'+name+'_N.png'),True),uv),norm.inputs['Color'])
        link(norm.outputs[0],shader.inputs['Normal'])
        split=nodes.new('ShaderNodeSeparateRGB')
        masks=packed(TILES/('T_Field_'+name+'_ORM.png'),True)
        # Interchange formats read these scalar defaults when the packed channels are unsupported.
        shader.inputs['Roughness'].default_value=masks.pixels[1]
        shader.inputs['Metallic'].default_value=masks.pixels[2]
        link(texture(masks,uv),split.inputs[0])
        link(split.outputs['G'],shader.inputs['Roughness'])
        link(split.outputs['B'],shader.inputs['Metallic'])
        result[name]=mat
    return result


@contextmanager
def fbx_colour_links(materials):
    # FBX has no portable equivalent for combining an albedo, UV1 tint and macro layer.
    # Provide the physical base texture directly while the FBX exporter reads these materials.
    restore=[]
    try:
        for mat in materials:
            nodes=mat.node_tree.nodes
            socket=nodes.get('Principled BSDF').inputs['Base Color']
            restore.append((mat,socket,socket.links[0].from_socket))
            base=next(n for n in nodes if n.type=='TEX_IMAGE' and n.image.name.endswith('_C.png'))
            mat.node_tree.links.new(base.outputs['Color'],socket)
        yield
    finally:
        for mat,socket,original in restore:
            mat.node_tree.links.new(original,socket)
