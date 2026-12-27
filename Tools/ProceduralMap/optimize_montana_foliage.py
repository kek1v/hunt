"""Optimize Montana foliage WPO disable distances and instance cull distances.

Applies GPU/VSM optimizations both to the PCG graph (/Game/PCG/PCG_HuntReserve2500Biome)
and directly to all live InstancedStaticMeshComponent / InstancedSkinnedMeshComponent
instances on /Game/Maps/L_HuntReserve_2500 without requiring full PCG regeneration.
"""

import unreal

LEVEL_PATH = "/Game/Maps/L_HuntReserve_2500"
PCG_GRAPH_PATH = "/Game/PCG/PCG_HuntReserve2500Biome"

# Distance constants (cm)
TREE_WPO_DISABLE = 8000       # 80 m: wind/player bending on trees & shrubs
PLANT_WPO_DISABLE = 3500      # 35 m: bending on flowers, bilberry, bracken ferns
BUSH_START_CULL = 18000       # 180 m
BUSH_END_CULL = 24000         # 240 m
BRANCH_START_CULL = 12000     # 120 m
BRANCH_END_CULL = 16000       # 160 m
LOG_START_CULL = 26000        # 260 m
LOG_END_CULL = 34000          # 340 m


def optimize_pcg_graph():
    eal = unreal.EditorAssetLibrary
    graph = unreal.load_asset(PCG_GRAPH_PATH)
    if not graph:
        raise RuntimeError(f"Failed to load PCG graph: {PCG_GRAPH_PATH}")

    updated_nodes = []

    for node in graph.nodes:
        title = str(node.get_editor_property("node_title"))
        settings = node.get_settings()
        if not settings:
            continue
        cls_name = settings.get_class().get_name()

        if cls_name == "PCGStaticMeshSpawnerSettings":
            ms = settings.get_editor_property("mesh_selector_parameters")
            if not ms or not hasattr(ms, "mesh_entries"):
                continue
            entries = list(ms.get_editor_property("mesh_entries"))
            changed = False
            for entry in entries:
                desc = entry.get_editor_property("descriptor")
                sm = desc.get_editor_property("static_mesh")
                if not sm:
                    continue
                sm_name = sm.get_name()

                if title in ("Spawn_Trees", "Spawn_Trees_Young", "Spawn_Trees_Deciduous"):
                    desc.set_editor_property("world_position_offset_disable_distance", TREE_WPO_DISABLE)
                    changed = True
                elif title == "Spawn_Bushes":
                    desc.set_editor_property("world_position_offset_disable_distance", TREE_WPO_DISABLE)
                    desc.set_editor_property("instance_start_cull_distance", BUSH_START_CULL)
                    desc.set_editor_property("instance_end_cull_distance", BUSH_END_CULL)
                    changed = True
                elif title == "Spawn_Deadwood":
                    desc.set_editor_property("evaluate_world_position_offset", False)
                    if "Branch" in sm_name:
                        desc.set_editor_property("instance_start_cull_distance", BRANCH_START_CULL)
                        desc.set_editor_property("instance_end_cull_distance", BRANCH_END_CULL)
                    else:
                        desc.set_editor_property("instance_start_cull_distance", LOG_START_CULL)
                        desc.set_editor_property("instance_end_cull_distance", LOG_END_CULL)
                    changed = True
                entry.set_editor_property("descriptor", desc)

            if changed:
                ms.set_editor_property("mesh_entries", entries)
                updated_nodes.append(title)

        elif cls_name == "PCGSkinnedMeshSpawnerSettings":
            sel = settings.get_editor_property("mesh_selector_parameters")
            if not sel:
                continue
            td = sel.get_editor_property("template_descriptor")
            changed = False

            if title in ("MontanaV2_Huckleberry_Spawn", "MontanaV2_Willow_Spawn"):
                td.set_editor_property("evaluate_world_position_offset", True)
                td.set_editor_property("world_position_offset_disable_distance", TREE_WPO_DISABLE)
                changed = True
            elif title in (
                "MontanaV2_Understory_Spawn",
                "MontanaV2_Wildflowers_Meadow_Spawn",
                "MontanaV2_Wildflowers_Forest_Spawn",
            ):
                td.set_editor_property("evaluate_world_position_offset", True)
                td.set_editor_property("world_position_offset_disable_distance", PLANT_WPO_DISABLE)
                changed = True
            elif title in (
                "MontanaV2_DeadStanding_Spawn",
                "MontanaV2_DeadLeaners_Spawn",
                "MontanaV2_DeadFallen_Spawn",
            ):
                td.set_editor_property("evaluate_world_position_offset", False)
                td.set_editor_property("world_position_offset_disable_distance", 0)
                changed = True

            if changed:
                sel.set_editor_property("template_descriptor", td)
                updated_nodes.append(title)

    eal.save_asset(PCG_GRAPH_PATH, only_if_is_dirty=False)
    unreal.log(f"[OptimizeMontana] Updated PCG nodes ({len(updated_nodes)}): {updated_nodes}")


def optimize_live_level_components():
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    ok = les.load_level(LEVEL_PATH)
    if not ok:
        raise RuntimeError(f"Failed to load level: {LEVEL_PATH}")

    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actors = eas.get_all_level_actors()

    stats = {
        "ism_trees": 0,
        "ism_bushes": 0,
        "ism_branches": 0,
        "ism_logs_dead": 0,
        "skm_shrubs": 0,
        "skm_plants": 0,
        "skm_dead_pines": 0,
    }

    for actor in actors:
        lbl = actor.get_actor_label()
        if "PCG_ReserveSector" not in lbl:
            continue

        actor.modify()

        for comp in actor.get_components_by_class(unreal.InstancedStaticMeshComponent):
            sm = comp.static_mesh
            if not sm:
                continue
            n = sm.get_name()
            if "spruce" in n.lower() or "Hemlock" in n:
                comp.set_editor_property("world_position_offset_disable_distance", TREE_WPO_DISABLE)
                stats["ism_trees"] += 1
            elif "Bush" in n:
                comp.set_editor_property("world_position_offset_disable_distance", TREE_WPO_DISABLE)
                comp.set_cull_distances(BUSH_START_CULL, BUSH_END_CULL)
                stats["ism_bushes"] += 1
            elif "Branch" in n:
                comp.set_editor_property("evaluate_world_position_offset", False)
                comp.set_cull_distances(BRANCH_START_CULL, BRANCH_END_CULL)
                stats["ism_branches"] += 1
            elif "DeadTree" in n or "FallenLog" in n:
                comp.set_editor_property("evaluate_world_position_offset", False)
                comp.set_cull_distances(LOG_START_CULL, LOG_END_CULL)
                stats["ism_logs_dead"] += 1

        for comp in actor.get_components_by_class(unreal.InstancedSkinnedMeshComponent):
            sk = comp.get_editor_property("skinned_asset")
            if not sk:
                continue
            n = sk.get_name()
            if "Shrub_" in n:
                comp.set_editor_property("evaluate_world_position_offset", True)
                comp.set_editor_property("world_position_offset_disable_distance", TREE_WPO_DISABLE)
                stats["skm_shrubs"] += 1
            elif "Plant_" in n:
                comp.set_editor_property("evaluate_world_position_offset", True)
                comp.set_editor_property("world_position_offset_disable_distance", PLANT_WPO_DISABLE)
                stats["skm_plants"] += 1
            elif "Tree_Dead_Pine" in n:
                comp.set_editor_property("evaluate_world_position_offset", False)
                comp.set_editor_property("world_position_offset_disable_distance", 0)
                stats["skm_dead_pines"] += 1

    saved_level = les.save_current_level()
    saved_dirty = unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True)
    unreal.log(f"[OptimizeMontana] Live component stats: {stats}, saved_level={saved_level}, saved_dirty={saved_dirty}")


if __name__ == "__main__":
    optimize_pcg_graph()
    optimize_live_level_components()
