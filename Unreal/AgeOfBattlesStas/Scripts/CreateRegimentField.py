"""Build the RegimentField level in a dedicated Unreal Editor commandlet."""

import unreal


MAP = "/Game/Battle/Maps/RegimentField"
FAB = "/Game/Fab/Free_LOWPO__Mercenary_Company___Low_Poly_Characters___Weapons"
assets = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)


def require_asset(path):
    asset = unreal.load_asset(path)
    if not asset:
        raise RuntimeError(f"Missing asset: {path}")
    return asset


def spawn(actor_class, name, xyz, rotation=(0, 0, 0)):
    pitch, yaw, roll = rotation
    actor = actors.spawn_actor_from_class(
        actor_class, unreal.Vector(*xyz), unreal.Rotator(pitch=pitch, yaw=yaw, roll=roll))
    if not actor:
        raise RuntimeError(f"Could not create {name}")
    actor.set_actor_label(name)
    return actor


def main():
    field_class = unreal.load_class(None, "/Script/RegimentBattleRuntime.RegimentBattleField")
    if not field_class:
        raise RuntimeError("Build AgeOfBattlesStasEditor before creating the battle level.")
    if assets.does_asset_exist(MAP):
        raise RuntimeError(f"{MAP} already exists. Move the level to a new name before regenerating.")

    swordsman = require_asset(f"{FAB}/Mercenary_Swordsman")
    archer = require_asset(f"{FAB}/Mercenary_Archer")
    captain = require_asset(f"{FAB}/Mercenary_Captain")
    world = unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
    if not world:
        raise RuntimeError(f"Could not create level: {MAP}")

    sun = spawn(unreal.DirectionalLight, "Afternoon light", (0, 0, 1500), (-49, -27, 0))
    sun.get_component_by_class(unreal.DirectionalLightComponent).set_intensity(5.0)
    spawn(unreal.SkyAtmosphere, "Sky atmosphere", (0, 0, 0))
    sky = spawn(unreal.SkyLight, "Sky fill", (0, 0, 600))
    sky.get_component_by_class(unreal.SkyLightComponent).set_editor_property(
        "real_time_capture", True)

    camera = spawn(unreal.CameraActor, "Battle overview camera", (0, -4150, 5300), (-52, 90, 0))
    camera.get_component_by_class(unreal.CameraComponent).set_field_of_view(50.0)
    spawn(unreal.PlayerStart, "Player start", (0, -1540, 100))
    field = spawn(field_class, "BattleCore — two companies of 50", (0, 0, 0))
    for name, value in (
        ("overview_camera", camera),
        ("swordsman_mesh", swordsman),
        ("archer_mesh", archer),
        ("captain_mesh", captain),
    ):
        field.set_editor_property(name, value)
    if not unreal.EditorLoadingAndSavingUtils.save_map(world, MAP):
        raise RuntimeError(f"Could not save level: {MAP}")
    unreal.log(f"RegimentField created: {MAP}")


main()
