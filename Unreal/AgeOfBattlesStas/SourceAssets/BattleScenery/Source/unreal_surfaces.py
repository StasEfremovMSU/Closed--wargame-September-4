"""Create the shared lit shader and bind the individual field surface instances."""
import unreal as ue
from surface_library import SURFACES, specular_for

EDIT=ue.MaterialEditingLibrary
PROP=ue.MaterialProperty
FOLDER='/BattleScenery/Materials'

def make_surfaces(import_file,assets,tools):
    def asset(name,cls,factory):
        path=FOLDER+'/'+name
        if assets.does_asset_exist(path):
            return assets.load_asset(path)
        return tools.create_asset(name,FOLDER,cls,factory())
    def save(obj):
        if not assets.save_loaded_asset(obj,False):
            raise RuntimeError('Could not save '+obj.get_path_name())
    def tile(family,channel):
        source='Textures/T_Field_'+family+'_'+channel+'.png'
        tex=import_file(source,FOLDER+'/Textures')
        if channel=='N':
            tex.set_editor_property('compression_settings',ue.TextureCompressionSettings.TC_NORMALMAP)
            tex.set_editor_property('flip_green_channel',True)
        elif channel=='ORM':
            tex.set_editor_property('compression_settings',ue.TextureCompressionSettings.TC_MASKS)
        tex.set_editor_property('srgb',channel=='C')
        save(tex)
        return tex
    tiles={family:{c:tile(family,c) for c in ('C','N','ORM')} for family in SURFACES}
    tint=import_file('T_FieldPalette.png',FOLDER)
    tint.set_editor_property('filter',ue.TextureFilter.TF_NEAREST)
    tint.set_editor_property('mip_gen_settings',ue.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    save(tint)
    macro=import_file('Textures/T_Field_Macro.png',FOLDER+'/Textures')
    macro.set_editor_property('compression_settings',ue.TextureCompressionSettings.TC_MASKS)
    macro.set_editor_property('srgb',False)
    save(macro)
    mat=asset('M_FieldPalette',ue.Material,ue.MaterialFactoryNew)
    EDIT.delete_all_material_expressions(mat)
    def expr(cls,x,y,**attrs):
        out=EDIT.create_material_expression(mat,cls,x,y)
        for key,value in attrs.items(): out.set_editor_property(key,value)
        return out
    def connect(a,output,b,input_name):
        if not EDIT.connect_material_expressions(a,output,b,input_name):
            raise RuntimeError('Missing shader connection '+input_name)
    def prop(a,output,p):
        if not EDIT.connect_material_property(a,output,p):
            raise RuntimeError('Missing shader property '+str(p))
    sampler=ue.MaterialSamplerType
    uv1=expr(ue.MaterialExpressionTextureCoordinate,-1030,-210,coordinate_index=1)
    swatch=expr(ue.MaterialExpressionTextureSample,-795,-210,texture=tint,sampler_type=sampler.SAMPLERTYPE_COLOR)
    connect(uv1,'',swatch,'')
    def parameter(label,channel,kind,y):
        return expr(ue.MaterialExpressionTextureSampleParameter2D,-800,y,
                    parameter_name=label,texture=tiles['Turf'][channel],sampler_type=kind)
    colour=parameter('Albedo','C',sampler.SAMPLERTYPE_COLOR,45)
    normal=parameter('Normal','N',sampler.SAMPLERTYPE_NORMAL,580)
    orm=parameter('OcclusionRoughnessMetallic','ORM',sampler.SAMPLERTYPE_MASKS,825)
    tinted=expr(ue.MaterialExpressionMultiply,-510,-50)
    connect(colour,'RGB',tinted,'A'); connect(swatch,'RGB',tinted,'B')
    macro_uv=expr(ue.MaterialExpressionTextureCoordinate,-1030,345,u_tiling=.065,v_tiling=.065)
    large=expr(ue.MaterialExpressionTextureSample,-800,325,texture=macro,sampler_type=sampler.SAMPLERTYPE_MASKS)
    connect(macro_uv,'',large,'')
    amount=expr(ue.MaterialExpressionScalarParameter,-530,490,parameter_name='LandscapeVariation',default_value=0.)
    variation=expr(ue.MaterialExpressionLinearInterpolate,-280,285,const_a=1.)
    connect(large,'RGB',variation,'B'); connect(amount,'',variation,'Alpha')
    final=expr(ue.MaterialExpressionMultiply,-50,0)
    connect(tinted,'',final,'A'); connect(variation,'',final,'B')
    prop(final,'',PROP.MP_BASE_COLOR); prop(normal,'RGB',PROP.MP_NORMAL)
    prop(orm,'R',PROP.MP_AMBIENT_OCCLUSION); prop(orm,'G',PROP.MP_ROUGHNESS); prop(orm,'B',PROP.MP_METALLIC)
    spec=expr(ue.MaterialExpressionScalarParameter,-255,1050,parameter_name='DielectricSpecular',default_value=.12)
    prop(spec,'',PROP.MP_SPECULAR)
    EDIT.set_base_material_usage(mat,ue.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    EDIT.recompile_material(mat)
    save(mat)
    result={}
    for family,definition in SURFACES.items():
        name='MI_Field_'+family
        inst=asset(name,ue.MaterialInstanceConstant,ue.MaterialInstanceConstantFactoryNew)
        EDIT.set_material_instance_parent(inst,mat)
        for label,channel in (('Albedo','C'),('Normal','N'),('OcclusionRoughnessMetallic','ORM')):
            EDIT.set_material_instance_texture_parameter_value(inst,label,tiles[family][channel])
            if EDIT.get_material_instance_texture_parameter_value(inst,label)!=tiles[family][channel]:
                raise RuntimeError(name+' '+label)
        EDIT.set_material_instance_scalar_parameter_value(inst,'LandscapeVariation',definition[3])
        EDIT.set_material_instance_scalar_parameter_value(inst,'DielectricSpecular',specular_for(family))
        EDIT.update_material_instance(inst)
        save(inst)
        result[name]=inst
    return result
