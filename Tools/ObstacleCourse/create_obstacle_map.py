"""Generate or rebuild the /Game/Maps/Gym/L_LocomotionGym obstacle course test map in UE 5.9."""
import unreal

MAP_PATH = "/Game/Maps/Gym/L_LocomotionGym"
GAMEMODE_PATH = "/Game/Core/BP_HuntGameMode.BP_HuntGameMode_C"


def build_obstacle_map():
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    if not les.new_level(MAP_PATH):
        raise RuntimeError(f"Failed to create new level at {MAP_PATH}")

    # 1. Sun Directional Light (crisp outdoor daylight angled to illuminate both sides of the avenue)
    sun = eas.spawn_actor_from_class(
        unreal.DirectionalLight,
        unreal.Vector(0.0, 0.0, 1200.0),
        unreal.Rotator(0.0, -48.0, -35.0),
    )
    sun.set_actor_label("SunLight")
    sun_comp = sun.light_component
    sun_comp.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
    sun_comp.set_editor_property("intensity", 8.5)
    sun_comp.set_editor_property("atmosphere_sun_light", True)
    sun_comp.set_editor_property("cast_shadows", True)

    # 2. Sky Atmosphere + Sky Light + Volumetric/Height Fog for soft ambient fill (zero pitch-black shadows)
    atmo = eas.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0.0, 0.0, 0.0))
    atmo.set_actor_label("SkyAtmosphere")

    sky = eas.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0.0, 0.0, 600.0))
    sky.set_actor_label("SkyLight")
    sky_comp = sky.light_component
    sky_comp.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
    sky_comp.set_editor_property("real_time_capture", True)
    sky_comp.set_editor_property("intensity", 1.25)

    fog = eas.spawn_actor_from_class(unreal.ExponentialHeightFog, unreal.Vector(0.0, 0.0, 200.0))
    fog.set_actor_label("HeightFog")
    fog_comp = fog.component
    fog_comp.set_editor_property("fog_density", 0.002)
    fog_comp.set_editor_property("fog_height_falloff", 0.2)

    # 3. Unbound Post Process Volume with balanced exposure for clear silhouette inspection
    ppv = eas.spawn_actor_from_class(unreal.PostProcessVolume, unreal.Vector(0.0, 0.0, 300.0))
    ppv.set_actor_label("GlobalPostProcess")
    ppv.set_editor_property("unbound", True)
    pp_settings = ppv.get_editor_property("settings")
    pp_settings.set_editor_property("override_auto_exposure_min_brightness", True)
    pp_settings.set_editor_property("override_auto_exposure_max_brightness", True)
    pp_settings.set_editor_property("auto_exposure_min_brightness", 0.35)
    pp_settings.set_editor_property("auto_exposure_max_brightness", 1.4)
    ppv.set_editor_property("settings", pp_settings)

    # 4. Spawn AHuntObstacleCourse at world origin
    course_cls = unreal.load_class(None, "/Script/hunt.HuntObstacleCourse")
    if not course_cls:
        raise RuntimeError("Could not load /Script/hunt.HuntObstacleCourse. Build huntEditor first.")
    course = eas.spawn_actor_from_class(course_cls, unreal.Vector(0.0, 0.0, 0.0), unreal.Rotator(0.0, 0.0, 0.0))
    course.set_actor_label("HuntObstacleCourse")
    course.rebuild_course()
    unreal.log(f"[OBSTACLE_MAP] Built AHuntObstacleCourse with {course.get_built_obstacle_count()} solid obstacles")

    # 5. PlayerStart on the spawn plaza facing +X down the central avenue
    ps = eas.spawn_actor_from_class(
        unreal.PlayerStart,
        unreal.Vector(0.0, 0.0, 102.0),
        unreal.Rotator(0.0, 0.0, 0.0),
    )
    ps.set_actor_label("PlayerStart_Gym")

    # 6. Assign BP_HuntGameMode as level GameMode override
    ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    world = ues.get_editor_world()
    ws = world.get_world_settings()
    gm_cls = unreal.load_class(None, GAMEMODE_PATH)
    if not gm_cls:
        raise RuntimeError(f"Could not load GameMode {GAMEMODE_PATH}")
    ws.set_editor_property("default_game_mode", gm_cls)

    if not les.save_current_level():
        raise RuntimeError(f"Failed to save level {MAP_PATH}")

    unreal.log(f"[OBSTACLE_MAP] Saved {MAP_PATH} successfully with GameMode={gm_cls.get_name()}")


if __name__ == "__main__":
    build_obstacle_map()
