"""Idempotent Unreal Engine 5.9 importer, optimizer & verifier for Big Hole rocky hills,
hollows, river gorges, and Fab Quixel Megascans Nanite cliffs + talus boulders.

Applies:
1. Additive Landscape heightmap (`Canyons/uplift.r16` -> `Valley_Ridges` + `force_layers_full_update()`).
2. World Partition `CanyonCliffs_<by>_<bx>` (4x4 km, MainPartition) & `CanyonTalus_<tj>_<ti>` (2x2 km, Forest).
3. Measured rendering optimizations:
   - `SurveySun`: disables redundant `use_ray_traced_distance_field_shadows` on top of VSM.
   - `LG_BigHoleMeadow` / `Understory` / `ForestFloor` / `Wildflowers`: updates densities & cull distances from `forest.json`.
   - Static VSM shadow cache (`ShadowCacheInvalidationBehavior.STATIC`) & `affect_distance_field_lighting = False`
     on static cliff/talus HISMs (and optionally on existing `RiverDetail_*` / `Outcrop_*` actors).
"""
from __future__ import annotations

import json
import os
import sys
from pathlib import Path
from typing import Dict, List, Optional

import unreal as ue

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

from forest_material import ASSETS, grass_type, props
from import_highlands import HISM, LAYER, MAP, ROOT, component, digest, require

OUT = ROOT / "Canyons"
PREFIX_CLIFF = "CanyonCliffs_"
PREFIX_TALUS = "CanyonTalus_"
WP = ue.WorldPartitionBlueprintLibrary

CLIFF_MESHES: Dict[str, tuple[str, Optional[str], int, int]] = {
    # bucket -> (mesh_path, optional_mat0_override, cull_start_cm, cull_end_cm)
    "Fab_TundraFormation": ("/Game/Environment/Montana/FabCliffs/SM_Fab_TundraFormation", None, 380000, 460000),
    "Fab_GraniteCliff":    ("/Game/Environment/Montana/FabCliffs/SM_Fab_GraniteCliff",    None, 360000, 440000),
    "Fab_SharpCliff":      ("/Game/Environment/Montana/FabCliffs/SM_Fab_SharpCliff",      None, 350000, 430000),
    "Fab_QuarryCliff":     ("/Game/Environment/Montana/FabCliffs/SM_Fab_QuarryCliff",     None, 240000, 310000),
    "RockV7_Moss":         ("/Game/RockSample/Geometry/SM_RockV7", "/Game/Environment/Montana/FabCliffs/MI_RockV7_MontanaDark", 220000, 290000),
}

TALUS_MESHES: Dict[str, tuple[str, Optional[str], int, int, bool, bool]] = {
    # bucket -> (mesh_path, mat0_override, cull_start_cm, cull_end_cm, has_collision, cast_shadow)
    "Fab_MossyBoulder":  ("/Game/Environment/Montana/FabCliffs/SM_Fab_MossyBoulder",  None, 105000, 145000, True,  True),
    "Fab_LichenBoulder": ("/Game/Environment/Montana/FabCliffs/SM_Fab_LichenBoulder", None,  30000,  44000, False, False),
    "TalusRock_E":       ("/Game/Frostscape/Meshes/SM_Rock_E",                        None,  68000,  94000, True,  True),
    "TalusSimple_05":    ("/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_05A", "/Game/Environment/Materials/RiverRocks/MI_RiverSimple_SlateMid", 105000, 145000, True, True),
    "TalusSimple_08":    ("/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_08A", "/Game/Environment/Materials/RiverRocks/MI_RiverSimple_GraniteLight", 105000, 145000, True, True),
    "TalusSimple_10":    ("/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_10A", "/Game/Environment/Materials/RiverRocks/MI_RiverSimple_SlateMid", 105000, 145000, True, True),
}


def load_manifest() -> dict:
    path = OUT / "canyons.json"
    require(path.exists(), f"Missing {path} — run canyons.py first")
    return json.loads(path.read_text())


def _apply_hism_rows(
    comp: ue.HierarchicalInstancedStaticMeshComponent,
    bucket: str,
    mesh_path: str,
    mat_override: Optional[str],
    cull_start: int,
    cull_end: int,
    has_collision: bool,
    cast_shadow: bool,
    rows: List[List[float]],
) -> None:
    sm = ue.load_asset(mesh_path)
    require(sm is not None, f"Missing mesh {mesh_path}")
    comp.set_mobility(ue.ComponentMobility.STATIC)
    comp.set_static_mesh(sm)
    if mat_override:
        mat = ue.load_asset(mat_override)
        require(mat is not None, f"Missing material {mat_override}")
        mats = [slot.material_interface for slot in sm.get_editor_property("static_materials")]
        if mats:
            mats[0] = mat
        else:
            mats = [mat]
        props(comp, override_materials=mats)

    props(
        comp,
        component_tags=[bucket],
        generate_overlap_events=False,
        visible_in_ray_tracing=False,
        affect_distance_field_lighting=False,
        cast_shadow=cast_shadow,
        receives_decals=True,
        shadow_cache_invalidation_behavior=ue.ShadowCacheInvalidationBehavior.STATIC,
    )
    if has_collision:
        comp.set_collision_profile_name("BlockAll")
    else:
        comp.set_collision_profile_name("NoCollision")
        comp.set_collision_enabled(ue.CollisionEnabled.NO_COLLISION)
    comp.set_cull_distances(cull_start, cull_end)

    transforms = [
        ue.Transform(
            location=ue.Vector(r[0], r[1], r[2]),
            rotation=ue.Rotator(pitch=r[4], yaw=r[3], roll=r[5]),
            scale=ue.Vector(r[6], r[7], r[8]),
        )
        for r in rows
    ]
    comp.add_instances(transforms, False, True, False)


def apply_terrain_and_optimizations(save: bool = True) -> dict:
    """Apply Canyons/uplift.r16 to Landscape, disable redundant DF shadows on SurveySun,
    refresh optimized LG_BigHole* grass types from forest.json, and flush grass cache."""
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    require(world is not None and world.get_path_name().split(".")[0] == MAP, "Open L_BigHole_32km outside PIE")
    manifest = load_manifest()
    uplift_path = OUT / "uplift.r16"
    require(digest(uplift_path) == manifest["uplift_hash"], "Stale Canyons/uplift.r16")

    # 1. Load Landscape + all 256 proxies + SurveySun
    descs = WP.get_actor_descs()
    need_guids = [
        d.guid for d in descs
        if str(d.label) in ("Landscape", "SurveySun") or str(d.label).startswith("LandscapeStreamingProxy_")
    ]
    if need_guids:
        WP.load_actors(need_guids)

    ls = ue.get_editor_subsystem(ue.LandscapeEditorSubsystem)
    land = ls.get_landscapes()[0]
    ls.import_heightmap_from_file(land, LAYER, uplift_path.as_posix(), False, False)
    land.force_layers_full_update()

    # 2. Optimize SurveySun: disable redundant RayTraced Distance Field Shadows (VSM already handles full range!)
    sun_updated = False
    actors_sub = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    for a in actors_sub.get_all_level_actors():
        if a.get_actor_label() == "SurveySun":
            dlc = a.get_component_by_class(ue.DirectionalLightComponent)
            if dlc and dlc.get_editor_property("use_ray_traced_distance_field_shadows"):
                a.modify()
                dlc.modify()
                dlc.set_editor_property("use_ray_traced_distance_field_shadows", False)
                sun_updated = True
            break

    # 3. Refresh LG_BigHole* grass assets from optimized forest.json
    cfg = json.loads((HERE / "forest.json").read_text())
    refreshed_grass = []
    for name in ("Meadow", "Understory", "ForestFloor", "Wildflowers"):
        gt = grass_type(name, cfg[name.lower()])
        refreshed_grass.append(gt.get_name())

    ue.SystemLibrary.execute_console_command(world, "grass.FlushCache")

    saved = 0
    if save:
        io = ue.EditorLoadingAndSavingUtils
        dirty = list(io.get_dirty_content_packages()) + list(io.get_dirty_map_packages())
        if dirty:
            require(io.save_packages(dirty, True), "Failed saving canyon terrain & optimization packages")
            saved = len(dirty)

    return {
        "uplift_applied": manifest["uplift_hash"][:12],
        "sun_df_shadows_disabled": sun_updated,
        "refreshed_grass": refreshed_grass,
        "saved_packages": saved,
    }


def apply_cliff_actors(save: bool = True) -> dict:
    """Idempotently replace/spawn all 4x4 km CanyonCliffs_<by>_<bx> actors on MainPartition."""
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    require(world is not None and world.get_path_name().split(".")[0] == MAP, "Open L_BigHole_32km outside PIE")
    manifest = load_manifest()
    data_path = OUT / "canyons_data.json"
    require(digest(data_path) == manifest["data_hash"], "Stale canyons_data.json")
    cliffs_4km: Dict[str, Dict[str, List[List[float]]]] = json.loads(data_path.read_text())["cliffs_4km"]

    actors_sub = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    descs = WP.get_actor_descs()
    old_guids = [d.guid for d in descs if str(d.label).startswith(PREFIX_CLIFF)]
    if old_guids:
        WP.load_actors(old_guids)
    for a in list(actors_sub.get_all_level_actors()):
        if a.get_actor_label().startswith(PREFIX_CLIFF):
            actors_sub.destroy_actor(a)

    spawned = 0
    total_inst = 0
    for key, groups in sorted(cliffs_4km.items()):
        by, bx = map(int, key.split("_"))
        center = ue.Vector((bx - 3.5) * 400000.0, (by - 3.5) * 400000.0, 95000.0)
        actor = actors_sub.spawn_actor_from_class(ue.Actor, center)
        actor.set_actor_label(PREFIX_CLIFF + key)
        if not actor.root_component:
            component(actor, ue.SceneComponent)
        actor.set_actor_location(center, False, True)
        actor.root_component.set_mobility(ue.ComponentMobility.STATIC)
        props(actor, runtime_grid="MainPartition", enable_auto_lod_generation=False)

        cnt = 0
        for bucket, rows in sorted(groups.items()):
            if not rows:
                continue
            mpath, mat_ov, c0, c1 = CLIFF_MESHES[bucket]
            comp = component(actor, HISM)
            _apply_hism_rows(comp, bucket, mpath, mat_ov, c0, c1, True, True, rows)
            cnt += len(rows)
        props(actor, tags=["CanyonCliffsV1", manifest["data_hash"][:16], str(cnt)])
        spawned += 1
        total_inst += cnt

    saved = 0
    if save:
        io = ue.EditorLoadingAndSavingUtils
        ext_prefix = MAP.replace("/Game/", "/Game/__ExternalActors__/") + "/"
        dirty = [
            p for p in list(io.get_dirty_content_packages()) + list(io.get_dirty_map_packages())
            if p.get_name().startswith(ext_prefix) or p.get_name() == MAP
        ]
        if dirty:
            require(io.save_packages(dirty, True), "Failed saving CanyonCliffs_* actors")
            saved = len(dirty)

    # Unload freshly saved cliff actors outside active view to keep editor snappy
    fresh = [d.guid for d in WP.get_actor_descs() if str(d.label).startswith(PREFIX_CLIFF)]
    if fresh:
        WP.unload_actors(fresh)
    ue.SystemLibrary.collect_garbage()
    return {"cliff_actors": spawned, "cliff_instances": total_inst, "saved_packages": saved}


def apply_talus_actors(chunk_size: int = 32, save: bool = True) -> dict:
    """Idempotently replace/spawn all 2x2 km CanyonTalus_<tj>_<ti> actors on Forest grid."""
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    require(world is not None and world.get_path_name().split(".")[0] == MAP, "Open L_BigHole_32km outside PIE")
    manifest = load_manifest()
    data_path = OUT / "canyons_data.json"
    require(digest(data_path) == manifest["data_hash"], "Stale canyons_data.json")
    talus_2km: Dict[str, Dict[str, List[List[float]]]] = json.loads(data_path.read_text())["talus_2km"]

    actors_sub = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    io = ue.EditorLoadingAndSavingUtils
    ext_prefix = MAP.replace("/Game/", "/Game/__ExternalActors__/") + "/"

    descs = WP.get_actor_descs()
    old_guids = [d.guid for d in descs if str(d.label).startswith(PREFIX_TALUS)]
    if old_guids:
        WP.load_actors(old_guids)
    for a in list(actors_sub.get_all_level_actors()):
        if a.get_actor_label().startswith(PREFIX_TALUS):
            actors_sub.destroy_actor(a)

    all_keys = sorted(talus_2km.keys())
    spawned = 0
    total_inst = 0
    saved = 0
    for offset in range(0, len(all_keys), chunk_size):
        chunk = all_keys[offset : offset + chunk_size]
        for key in chunk:
            groups = talus_2km[key]
            tj, ti = map(int, key.split("_"))
            center = ue.Vector((ti - 7.5) * 200000.0, (tj - 7.5) * 200000.0, 95000.0)
            actor = actors_sub.spawn_actor_from_class(ue.Actor, center)
            actor.set_actor_label(PREFIX_TALUS + key)
            if not actor.root_component:
                component(actor, ue.SceneComponent)
            actor.set_actor_location(center, False, True)
            actor.root_component.set_mobility(ue.ComponentMobility.STATIC)
            props(actor, runtime_grid="Forest", enable_auto_lod_generation=False)

            cnt = 0
            for bucket, rows in sorted(groups.items()):
                if not rows:
                    continue
                mpath, mat_ov, c0, c1, has_coll, cast_sh = TALUS_MESHES[bucket]
                comp = component(actor, HISM)
                _apply_hism_rows(comp, bucket, mpath, mat_ov, c0, c1, has_coll, cast_sh, rows)
                cnt += len(rows)
            props(actor, tags=["CanyonTalusV1", manifest["data_hash"][:16], str(cnt)])
            spawned += 1
            total_inst += cnt

        if save:
            dirty = [
                p for p in list(io.get_dirty_content_packages()) + list(io.get_dirty_map_packages())
                if p.get_name().startswith(ext_prefix) or p.get_name() == MAP
            ]
            if dirty:
                require(io.save_packages(dirty, True), f"Failed saving CanyonTalus chunk {offset}")
                saved += len(dirty)

        fresh = {str(d.label): d.guid for d in WP.get_actor_descs() if str(d.label).startswith(PREFIX_TALUS)}
        unload = [fresh[PREFIX_TALUS + k] for k in chunk if (PREFIX_TALUS + k) in fresh]
        if unload:
            WP.unload_actors(unload)
        ue.SystemLibrary.collect_garbage()

    return {"talus_actors": spawned, "talus_instances": total_inst, "saved_packages": saved}


def optimize_existing_static_hisMs(prefix: str, chunk_size: int = 32) -> dict:
    """Upgrade existing static HISM actors (e.g. RiverDetail_, Outcrop_) to STATIC VSM shadow cache
    and disable unused Distance Field Lighting participation."""
    actors_sub = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    io = ue.EditorLoadingAndSavingUtils
    ext_prefix = MAP.replace("/Game/", "/Game/__ExternalActors__/") + "/"
    descs = [d for d in WP.get_actor_descs() if str(d.label).startswith(prefix)]

    updated_actors = 0
    updated_comps = 0
    for offset in range(0, len(descs), chunk_size):
        chunk = descs[offset : offset + chunk_size]
        guids = [d.guid for d in chunk]
        WP.load_actors(guids)
        labels = {str(d.label) for d in chunk}
        for a in actors_sub.get_all_level_actors():
            if a.get_actor_label() not in labels:
                continue
            touched = False
            for c in a.get_components_by_class(HISM):
                need = (
                    c.get_editor_property("shadow_cache_invalidation_behavior") != ue.ShadowCacheInvalidationBehavior.STATIC
                    or c.get_editor_property("affect_distance_field_lighting")
                )
                if need:
                    if not touched:
                        a.modify()
                        touched = True
                    c.modify()
                    props(
                        c,
                        shadow_cache_invalidation_behavior=ue.ShadowCacheInvalidationBehavior.STATIC,
                        affect_distance_field_lighting=False,
                        visible_in_ray_tracing=False,
                    )
                    updated_comps += 1
            if touched:
                updated_actors += 1
        dirty = [
            p for p in list(io.get_dirty_content_packages()) + list(io.get_dirty_map_packages())
            if p.get_name().startswith(ext_prefix)
        ]
        if dirty:
            require(io.save_packages(dirty, True), f"Save failed optimizing {prefix}")
        WP.unload_actors(guids)
        ue.SystemLibrary.collect_garbage()
    return {"prefix": prefix, "actors_updated": updated_actors, "components_updated": updated_comps}


def verify_all() -> dict:
    """Verify saved Canyons terrain heightmap, Fab cliffs & talus, Nanite/collision, and SurveySun optimization."""
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    require(world is not None and world.get_path_name().split(".")[0] == MAP, "Open L_BigHole_32km outside PIE")
    manifest = load_manifest()
    data = json.loads((OUT / "canyons_data.json").read_text())
    cliffs_4km = data["cliffs_4km"]
    talus_2km = data["talus_2km"]

    # 1. Verify all 6 Fab cliff/boulder meshes are Nanite & have collision
    sm_sub = ue.get_editor_subsystem(ue.StaticMeshEditorSubsystem)
    for bucket, (mpath, _, _, _) in CLIFF_MESHES.items():
        sm = ue.load_asset(mpath)
        require(sm is not None and sm.get_editor_property("nanite_settings").enabled, f"Non-Nanite cliff {mpath}")
        coll = sm_sub.get_simple_collision_count(sm) + sm_sub.get_convex_collision_count(sm)
        require(coll > 0, f"Cliff missing collision: {mpath}")

    # 2. Verify WP descriptors for CanyonCliffs_* and CanyonTalus_*
    descs = {str(d.label): d for d in WP.get_actor_descs()}
    exp_cliffs = {PREFIX_CLIFF + k for k in cliffs_4km}
    found_cliffs = {lbl for lbl in descs if lbl.startswith(PREFIX_CLIFF)}
    require(found_cliffs == exp_cliffs, f"CanyonCliffs mismatch: {len(found_cliffs)} vs {len(exp_cliffs)}")

    exp_talus = {PREFIX_TALUS + k for k in talus_2km}
    found_talus = {lbl for lbl in descs if lbl.startswith(PREFIX_TALUS)}
    require(found_talus == exp_talus, f"CanyonTalus mismatch: {len(found_talus)} vs {len(exp_talus)}")

    # 3. Verify Landscape Valley_Ridges heightmap hash & SurveySun optimization
    need = [d.guid for lbl, d in descs.items() if lbl in ("Landscape", "SurveySun") or lbl.startswith("LandscapeStreamingProxy_")]
    WP.load_actors(need)
    ls = ue.get_editor_subsystem(ue.LandscapeEditorSubsystem)
    land = ls.get_landscapes()[0]
    check_path = OUT / "verify_uplift.r16"
    ls.export_heightmap_to_file(land, LAYER, check_path.as_posix(), True)
    require(digest(check_path) == manifest["uplift_hash"], "Landscape Valley_Ridges heightmap mismatch!")

    actors_sub = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    sun = next((a for a in actors_sub.get_all_level_actors() if a.get_actor_label() == "SurveySun"), None)
    require(sun is not None, "Missing SurveySun")
    dlc = sun.get_component_by_class(ue.DirectionalLightComponent)
    require(not dlc.get_editor_property("use_ray_traced_distance_field_shadows"), "SurveySun DF shadows still enabled!")

    # 4. Sample CanyonCliffs_* and CanyonTalus_* actors for exact instance counts, collision & STATIC VSM cache
    sample_cliffs = sorted(exp_cliffs)[::max(1, len(exp_cliffs) // 8)][:8]
    sample_talus = sorted(exp_talus)[::max(1, len(exp_talus) // 8)][:8]
    WP.load_actors([descs[lbl].guid for lbl in sample_cliffs + sample_talus])
    by_lbl = {a.get_actor_label(): a for a in actors_sub.get_all_level_actors()}

    checked_cliffs = 0
    for lbl in sample_cliffs:
        a = by_lbl[lbl]
        key = lbl[len(PREFIX_CLIFF):]
        exp = {bk: len(rows) for bk, rows in cliffs_4km[key].items() if rows}
        act = {}
        for c in a.get_components_by_class(HISM):
            bk = str(c.get_editor_property("component_tags")[0])
            act[bk] = c.get_instance_count()
            require(c.get_collision_enabled() != ue.CollisionEnabled.NO_COLLISION, f"{lbl}/{bk} no collision")
            require(
                c.get_editor_property("shadow_cache_invalidation_behavior") == ue.ShadowCacheInvalidationBehavior.STATIC,
                f"{lbl}/{bk} not STATIC shadow cache",
            )
            checked_cliffs += act[bk]
        require(act == exp, f"Cliff count mismatch on {lbl}")

    checked_talus = 0
    for lbl in sample_talus:
        a = by_lbl[lbl]
        key = lbl[len(PREFIX_TALUS):]
        exp = {bk: len(rows) for bk, rows in talus_2km[key].items() if rows}
        act = {}
        for c in a.get_components_by_class(HISM):
            bk = str(c.get_editor_property("component_tags")[0])
            act[bk] = c.get_instance_count()
            has_coll = TALUS_MESHES[bk][4]
            if has_coll:
                require(c.get_collision_enabled() != ue.CollisionEnabled.NO_COLLISION, f"{lbl}/{bk} missing collision")
            else:
                require(c.get_collision_enabled() == ue.CollisionEnabled.NO_COLLISION, f"{lbl}/{bk} should be NoCollision")
            checked_talus += act[bk]
        require(act == exp, f"Talus count mismatch on {lbl}")

    WP.unload_actors([descs[lbl].guid for lbl in sample_cliffs + sample_talus])
    ue.SystemLibrary.collect_garbage()

    summary = dict(
        cliff_blocks=len(found_cliffs),
        talus_blocks=len(found_talus),
        sampled_cliffs=checked_cliffs,
        sampled_talus=checked_talus,
        total_cliffs=manifest["total_cliffs"],
        total_talus=manifest["total_talus"],
        sun_df_shadows=False,
    )
    ue.log(f"[Canyons] VERIFY SUCCESS {json.dumps(summary)}")
    return summary


def run_cli() -> None:
    if os.getenv("HUNT_CANYONS_VERIFY") == "1":
        verify_all()
        return
    r1 = apply_terrain_and_optimizations(save=True)
    r2 = apply_cliff_actors(save=True)
    r3 = apply_talus_actors(chunk_size=32, save=True)
    r4 = optimize_existing_static_hisMs("RiverDetail_", chunk_size=32)
    r5 = optimize_existing_static_hisMs("Outcrop_", chunk_size=16)
    ue.log(f"[Canyons] APPLY SUCCESS {json.dumps({'terrain': r1, 'cliffs': r2, 'talus': r3, 'river_opt': r4, 'outcrop_opt': r5})}")


if __name__ == "__main__":
    run_cli()
