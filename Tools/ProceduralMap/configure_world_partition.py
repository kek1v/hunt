"""Configure World Partition streaming and Always-Loaded actors on L_HuntReserve_2500.

Run AFTER WorldPartitionConvertCommandlet has converted /Game/Maps/L_HuntReserve_2500.
Ensures:
- WaterZone, WaterBodies, BakedShallowWaterRiver, RiverRockyArmor, LakePebbleBeach,
  lighting, fog, post-process, PlayerStart, and wildlife remain Always Loaded.
- All 9 PCG_ReserveSector_* actors and LandscapeStreamingProxies are Spatially Loaded
  so distant forest sectors stream out cleanly.
- Streaming LoadingRange is tuned to 900 m (90000 cm) for hunting long-range sightlines.
"""

import unreal

LEVEL_PATH = "/Game/Maps/L_HuntReserve_2500"
LOADING_RANGE_CM = 90000  # 900 m streaming radius around player
CELL_SIZE_CM = 25600      # 256 m grid cell size

ALWAYS_LOADED_CLASSES = {
    "WaterZone",
    "WaterBodyRiver",
    "WaterBodyLake",
    "WaterBodyOcean",
    "WaterBodyIsland",
    "WaterBodyExclusionVolume",
    "ShallowWaterRiver",
    "LandscapeWaterBrushManager",
    "DirectionalLight",
    "SkyLight",
    "SkyAtmosphere",
    "VolumetricCloud",
    "ExponentialHeightFog",
    "PostProcessVolume",
    "PlayerStart",
    "Landscape",
    "WorldDataLayers",
    "WorldPartitionMiniMap",
    "WorldPartitionHLOD",
    "PCGWorldActor",
}

ALWAYS_LOADED_NAME_TOKENS = (
    "HuntWater",
    "HuntShallowWater",
    "HuntRiverRockyArmor",
    "HuntRiverSpline",
    "HuntLakePebbleBeach",
    "HuntFloatingLog",
    "HuntRoeDeer",
    "PlayerStart",
    "Sun_DirectionalLight",
    "SkyLight",
    "ValleyMist",
    "GlobalPostProcess",
    "WaterBrushManager",
)


def main():
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if not les.load_level(LEVEL_PATH):
        raise RuntimeError(f"Failed to load level: {LEVEL_PATH}")

    ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    world = ues.get_editor_world()
    ws = world.get_world_settings()

    # Load all World Partition actor descriptors so every actor can be configured
    all_descs = unreal.WorldPartitionBlueprintLibrary.get_actor_descs()
    guids = [d.guid for d in all_descs]
    unreal.log(f"[ConfigureWP] Found {len(guids)} World Partition actor descriptors.")
    if guids:
        unreal.WorldPartitionBlueprintLibrary.load_actors(guids)

    # Tune World Partition Runtime Hash streaming range (try subobject lookup cleanly)
    wp = ws.get_editor_property("world_partition") if ws else None
    if not wp:
        raise RuntimeError("World Partition is NOT enabled on L_HuntReserve_2500!")

    rt_hash = None
    for sub_name in ("WorldPartitionRuntimeHashSet", "WorldPartitionRuntimeHashSet_0", "WorldPartitionRuntimeSpatialHash", "WorldPartitionRuntimeSpatialHash_0"):
        obj = unreal.find_object(wp, sub_name)
        if obj:
            rt_hash = obj
            break

    if rt_hash:
        hash_cls = rt_hash.get_class().get_name()
        unreal.log(f"[ConfigureWP] Found RuntimeHash subobject: {rt_hash.get_name()} ({hash_cls})")
        if hash_cls == "WorldPartitionRuntimeHashSet":
            parts = list(rt_hash.get_editor_property("runtime_partitions"))
            for part_desc in parts:
                main_layer = part_desc.get_editor_property("main_layer")
                if main_layer:
                    main_layer.modify()
                    main_layer.set_editor_property("loading_range", LOADING_RANGE_CM)
                    try:
                        main_layer.set_editor_property("cell_size", CELL_SIZE_CM)
                    except Exception:
                        pass
                    unreal.log(
                        f"[ConfigureWP] Partition '{part_desc.get_editor_property('name')}': "
                        f"LoadingRange={LOADING_RANGE_CM}, CellSize={CELL_SIZE_CM}"
                    )
            rt_hash.modify()
            rt_hash.set_editor_property("runtime_partitions", parts)
        elif hash_cls == "WorldPartitionRuntimeSpatialHash":
            grids = list(rt_hash.get_editor_property("grids"))
            for g in grids:
                g.set_editor_property("loading_range", LOADING_RANGE_CM)
                g.set_editor_property("cell_size", CELL_SIZE_CM)
            rt_hash.modify()
            rt_hash.set_editor_property("grids", grids)
    else:
        unreal.log("[ConfigureWP] RuntimeHash subobject not exposed by name; default UE 5.9 LoadingRange applies (can be adjusted in World Settings -> World Partition).")

    # Configure IsSpatiallyLoaded on every actor in the level
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actors = eas.get_all_level_actors()

    always_loaded_count = 0
    spatially_loaded_count = 0
    pcg_sectors_spatial = 0
    proxies_spatial = 0
    shallow_water_ok = False

    for actor in actors:
        cls = actor.get_class().get_name()
        lbl = actor.get_actor_label()

        if lbl == "HuntShallowWaterRiver" or cls == "ShallowWaterRiver":
            for c in actor.get_components_by_class(unreal.ActorComponent):
                if "BakedShallowWaterSimulationComponent" in c.get_name():
                    shallow_water_ok = True

        # Determine streaming policy
        if "PCG_ReserveSector" in lbl:
            should_spatial = True
            pcg_sectors_spatial += 1
        elif cls == "LandscapeStreamingProxy":
            should_spatial = True
            proxies_spatial += 1
        elif cls in ALWAYS_LOADED_CLASSES or any(tok in lbl for tok in ALWAYS_LOADED_NAME_TOKENS):
            should_spatial = False
        else:
            # Keep default (spatially loaded for regular props)
            should_spatial = True

        try:
            cur_spatial = actor.get_editor_property("is_spatially_loaded")
            if cur_spatial != should_spatial:
                actor.modify()
                actor.set_editor_property("is_spatially_loaded", should_spatial)
                unreal.log(f"[ConfigureWP] Changed IsSpatiallyLoaded on {lbl} ({cls}): {cur_spatial} -> {should_spatial}")
        except Exception as exc:
            unreal.log_warning(f"[ConfigureWP] Skipped IsSpatiallyLoaded on {lbl} ({cls}): {exc}")

        if should_spatial:
            spatially_loaded_count += 1
        else:
            always_loaded_count += 1

    # Verify WPO/Cull optimizations survived World Partition conversion
    verify_opt = {}
    for actor in actors:
        if actor.get_actor_label() == "PCG_ReserveSector_2_1":
            for c in actor.get_components_by_class(unreal.InstancedStaticMeshComponent):
                sm = c.static_mesh
                if not sm or c.get_instance_count() == 0:
                    continue
                n = sm.get_name()
                if "Bush" in n and "ism_bush" not in verify_opt:
                    verify_opt["ism_bush"] = (c.get_editor_property("world_position_offset_disable_distance"), c.get_editor_property("instance_end_cull_distance"))
                elif ("spruce" in n.lower() or "Hemlock" in n) and "ism_tree" not in verify_opt:
                    verify_opt["ism_tree"] = (c.get_editor_property("world_position_offset_disable_distance"), c.get_editor_property("instance_end_cull_distance"))
                elif "Branch" in n and "ism_branch" not in verify_opt:
                    verify_opt["ism_branch"] = (c.get_editor_property("evaluate_world_position_offset"), c.get_editor_property("instance_end_cull_distance"))
            for c in actor.get_components_by_class(unreal.InstancedSkinnedMeshComponent):
                sk = c.get_editor_property("skinned_asset")
                if not sk or c.get_instance_count() == 0:
                    continue
                n = sk.get_name()
                if "Plant_" in n and "skm_plant" not in verify_opt:
                    verify_opt["skm_plant"] = (c.get_editor_property("world_position_offset_disable_distance"), c.get_editor_property("instance_end_cull_distance"))
                elif "Shrub_" in n and "skm_shrub" not in verify_opt:
                    verify_opt["skm_shrub"] = (c.get_editor_property("world_position_offset_disable_distance"), c.get_editor_property("instance_end_cull_distance"))
                elif "Tree_Dead_Pine" in n and "skm_dead_pine" not in verify_opt:
                    verify_opt["skm_dead_pine"] = (c.get_editor_property("evaluate_world_position_offset"), c.get_editor_property("instance_end_cull_distance"))
            break

    saved_level = les.save_current_level()
    saved_dirty = unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True)

    unreal.log(
        f"[ConfigureWP] Done: total_actors={len(actors)}, always_loaded={always_loaded_count}, "
        f"spatially_loaded={spatially_loaded_count}, pcg_sectors_spatial={pcg_sectors_spatial}, "
        f"landscape_proxies={proxies_spatial}, shallow_water_ok={shallow_water_ok}, "
        f"verify_opt={verify_opt}, saved_level={saved_level}, saved_dirty={saved_dirty}"
    )


if __name__ == "__main__":
    main()
