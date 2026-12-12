"""Run in the AgeOfBattlesStas Unreal Python commandlet."""
from pathlib import Path
import sys
import unreal as ue
root=Path(__file__).resolve().parents[1]
folder='/BattleScenery/Meshes/RoyalCastle'
tower_chamber_floors={'TowerRound':740,'TowerRoundHigh':980}
towers_only='--towers-only' in sys.argv[1:]
open_tower_only='--open-tower-only' in sys.argv[1:]
lib=ue.AssetToolsHelpers.get_asset_tools()
assets=ue.get_editor_subsystem(ue.EditorAssetSubsystem)
registry=ue.AssetRegistryHelpers.get_asset_registry()
registry.scan_paths_synchronous([folder],True)
edit=ue.MaterialEditingLibrary
def imported(file,where,options=None):
    task=ue.AssetImportTask()
    for k,v in dict(filename=str(file),destination_path=where,replace_existing=True,automated=True,save=True).items():task.set_editor_property(k,v)
    if options:
        task.options=options
        task.factory=ue.FbxFactory()
    lib.import_asset_tasks([task])
    ob=ue.load_asset(where+'/'+file.stem)
    assert ob is not None, file
    return ob
materials={n:ue.load_asset('/BattleScenery/Meshes/AntiqueFortress/Materials/M_Fort'+n) for n in ('Cedar','Ashlar','Paving','Limestone','Iron')}
assert all(materials.values())
for name,colour in [('Clay',None),('Slate',None),('Glass',(.055,.105,.115)),('Shadow',(.06,.041,.025))]:
    path=folder+'/Materials/M_'+name
    if towers_only or open_tower_only:
        materials[name]=ue.load_asset(path)
        assert materials[name],path
        continue
    material=ue.load_asset(path) if assets.does_asset_exist(path) else lib.create_asset('M_'+name,folder+'/Materials',ue.Material,ue.MaterialFactoryNew())
    edit.delete_all_material_expressions(material)
    if colour:
        node=edit.create_material_expression(material,ue.MaterialExpressionConstant3Vector,-300,0)
        node.constant=ue.LinearColor(*colour,1)
        pin=''
    else:
        node=edit.create_material_expression(material,ue.MaterialExpressionTextureSample,-300,0)
        node.texture=imported(root/'Source'/(name+'.png'),folder+'/Textures')
        pin='RGB'
    edit.connect_material_property(node,pin,ue.MaterialProperty.MP_BASE_COLOR)
    rough=edit.create_material_expression(material,ue.MaterialExpressionConstant,-300,220)
    rough.r=.39 if name=='Glass' else .79
    edit.connect_material_property(rough,'',ue.MaterialProperty.MP_ROUGHNESS)
    edit.set_base_material_usage(material,ue.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    edit.recompile_material(material)
    assets.save_loaded_asset(material,False)
    materials[name]=material

def set_garrison_sockets(mesh,height):
    # Stand inside the chamber facing four of the original embrasures.
    positions=[(91.11,125.40,54),(-91.11,125.40,126),(-91.11,-125.40,-126),(91.11,-125.40,-54)]
    for index,(x,y,yaw) in enumerate(positions,1):
        name=f'Soldier{index:02}'
        socket=mesh.find_socket(name)
        if socket is None:
            socket=ue.new_object(ue.StaticMeshSocket,outer=mesh)
            socket.set_editor_property('socket_name',name)
            mesh.add_socket(socket)
        socket.relative_location=ue.Vector(x,y,height)
        socket.relative_rotation=ue.Rotator(yaw=yaw)
        socket.relative_scale=ue.Vector(1,1,1)
        assert mesh.find_socket(name)==socket,(mesh,name)

ui=ue.FbxImportUI()
ui.automated_import_should_detect_type=False
ui.mesh_type_to_import=ue.FBXImportType.FBXIT_STATIC_MESH
ui.import_mesh=True;ui.import_as_skeletal=False;ui.import_animations=False
ui.import_textures=False;ui.import_materials=False
ui.static_mesh_import_data.combine_meshes=True
ui.static_mesh_import_data.auto_generate_collision=False
expected={'KeepTerrace':(1530.5,1627.5),'KeepTerraceBase':(1524,869.5),'KeepUpperTower':(537,869.5),'KeepGabled':(1549,1627.5),'TowerRound':(600,1205),'TowerRoundHigh':(600,1445),'TowerRoundHighOpen':(556,1177),'WallBartizan':(221.76,522),'RoofTurret':(257.04,488.75),'BridgeArch':(500,219),'BridgePier':(76,80),'BridgeRamp':(500,299)}
for file in sorted((root/'Models').glob('*.fbx')):
    if towers_only and file.stem not in tower_chamber_floors:
        continue
    if open_tower_only and file.stem != 'TowerRoundHighOpen':
        continue
    mesh=imported(file,folder,ui)
    for index, slot in enumerate(mesh.static_materials):
        label=str(slot.get_editor_property('imported_material_slot_name'))
        mesh.set_material(index,materials[label])
        assert mesh.get_material(index)==materials[label],(file,label)
    mesh.get_editor_property('body_setup').set_editor_property('collision_trace_flag',ue.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
    if file.stem in tower_chamber_floors:
        set_garrison_sockets(mesh,tower_chamber_floors[file.stem])
    b=mesh.get_bounding_box()
    width,height=expected[file.stem]
    assert abs(b.max.x-b.min.x-width)<1 and abs(b.max.z-b.min.z-height)<1,(file,b,width,height)
    if file.stem in tower_chamber_floors:
        assert abs(b.max.y-b.min.y-width)<1,(file,b,width)
    assert all(s.material_interface for s in mesh.static_materials)
    assert assets.save_loaded_asset(mesh,False),file
    ue.log('ROYAL VERIFIED '+file.stem)
assert len(list((root/'Models').glob('*.fbx')))==len(expected)
