"""Upgrade baseline editor lighting on L_BigHole_32km (SurveySun, SurveySky, SurveyAtmosphere).

Preserves World Partition setup and VerifyCanyons requirements (use_ray_traced_distance_field_shadows=False).
Saves only the modified external actor packages for the three always-loaded lighting actors.
"""

import unreal as ue

MAP = "/Game/Maps/Montana/L_BigHole_32km"


def require(cond, msg):
    if not cond:
        raise RuntimeError(msg)


def main():
    ed = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
    world = ed.get_editor_world()
    require(world and world.get_path_name().split(".")[0] == MAP, f"Expected map {MAP}")

    actors_sub = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    by_label = {a.get_actor_label(): a for a in actors_sub.get_all_level_actors()}

    sun = by_label.get("SurveySun")
    sky = by_label.get("SurveySky")
    atmo = by_label.get("SurveyAtmosphere")
    require(sun and sky and atmo, "Missing SurveySun, SurveySky, or SurveyAtmosphere on L_BigHole_32km")

    # 1. SurveySun: crisp Montana morning key light, soft penumbra, subtle contact shadows & light shafts, DF shadows OFF.
    sun.modify()
    sun.set_actor_rotation(ue.Rotator(pitch=-26.0, yaw=46.0, roll=0.0), False)
    sun_c = sun.get_components_by_class(ue.DirectionalLightComponent)[0]
    sun_c.modify()
    sun_c.set_editor_property("intensity", 9.4)
    sun_c.set_editor_property("use_temperature", True)
    sun_c.set_editor_property("temperature", 5750.0)
    sun_c.set_editor_property("light_source_angle", 0.78)
    sun_c.set_editor_property("light_source_soft_angle", 0.95)
    sun_c.set_editor_property("indirect_lighting_intensity", 1.28)
    sun_c.set_editor_property("volumetric_scattering_intensity", 0.65)
    sun_c.set_editor_property("contact_shadow_length", 0.075)
    sun_c.set_editor_property("enable_light_shaft_occlusion", True)
    sun_c.set_editor_property("occlusion_mask_darkness", 0.30)
    sun_c.set_editor_property("use_ray_traced_distance_field_shadows", False)

    # 2. SurveySky: real-time capture with richer forested lower-hemisphere ground bounce (no crushed conifer undersides).
    sky.modify()
    sky_c = sky.get_components_by_class(ue.SkyLightComponent)[0]
    sky_c.modify()
    sky_c.set_editor_property("intensity", 1.38)
    sky_c.set_editor_property("indirect_lighting_intensity", 1.28)
    sky_c.set_editor_property("real_time_capture", True)
    sky_c.set_editor_property("lower_hemisphere_is_black", True)
    sky_c.set_editor_property("lower_hemisphere_color", ue.LinearColor(0.105, 0.118, 0.086, 1.0))

    # 3. SurveyAtmosphere: forested Montana ground albedo, ozone blue-hour depth, multi-scattering & mountain aerial perspective.
    atmo.modify()
    atmo_c = atmo.get_components_by_class(ue.SkyAtmosphereComponent)[0]
    atmo_c.modify()
    atmo_c.set_editor_property("ground_albedo", ue.Color(92, 107, 74, 255))
    atmo_c.set_editor_property("multi_scattering_factor", 1.25)
    atmo_c.set_editor_property("other_absorption_scale", 0.0024)
    atmo_c.set_editor_property("aerial_pespective_view_distance_scale", 1.14)
    atmo_c.set_editor_property("height_fog_contribution", 1.0)

    # Save only the three external actor packages.
    packages = [sun.get_package(), sky.get_package(), atmo.get_package()]
    require(ue.EditorLoadingAndSavingUtils.save_packages(packages, False), "Failed to save Big Hole lighting packages")
    ue.log(f"[BigHoleLighting] Saved {len(packages)} lighting external actor packages successfully")


if __name__ == "__main__":
    main()
