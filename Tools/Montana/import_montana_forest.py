"""Idempotent Unreal Engine 5.9 importer & verifier for expanded Montana Nanite Forest.

Replaces legacy HillTree_02 & Frostscape Hemlock/Crown/Snag trees across L_BigHole_32km
with 21 photorealistic Quixel Megascans Nanite Foliage tree slots (6 Montana species:
Pine, Engelmann Spruce, Western Larch, Riparian Black Alder, Quaking Aspen, Dead Pine Snags)
with mossy bark materials, updates Outcrop_Spring trees, updates T_BigHoleBiomes, and spawns
2x2 km ForestDetail_<tj>_<ti> actors (10 photogrammetry Stump_Scanned meshes, fallen logs,
deadwood branches, mossy mounds, ferns, lush bushes, and real M_Montana_MossDecal decals).
"""
from __future__ import annotations

import json
import os
import re
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import unreal as ue

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

from forest_material import ASSETS, FOLDER, props, summer_materials
from import_highlands import HISM, MAP, ROOT, component, digest, require
from import_rivers import BIOMES_TEX, import_mask_texture

OUT = ROOT / "MontanaForest"
PREFIX_WOOD = "Woodland_"
PREFIX_DETAIL = "ForestDetail_"
MOSS_DECAL_MAT = "/Game/Environment/Montana/Trees/M_Montana_MossDecal"
MOSS_MOUND_MAT = "/Game/Environment/Montana/Trees/M_Montana_MossMound"
HIDE_SNOW_MAT = "/Game/Environment/Montana/M_BigHoleHideSnow"

WP = ue.WorldPartitionBlueprintLibrary
TOOLS = ue.HuntForestEditorLibrary

DETAIL_MESHES: Dict[str, str] = {
    **{f"Stump_{i}": f"/Game/Stump_Scanned/Meshes/Stump_{i}_mesh" for i in range(1, 11)},
    "FallenLog_01": "/Game/BlackCherryBrokenTrunks01/2_Low/Static_Meshes/SM_BlackCherryBrokenTrunk01_LOW",
    "FallenLog_02": "/Game/BlackCherryBrokenTrunks01/2_Low/Static_Meshes/SM_BlackCherryBrokenTrunk02_LOW",
    **{f"Branch_{c}": f"/Game/Frostscape/Meshes/SM_Branch_{c}" for c in "ABCDE"},
    "MossMound_A": "/Game/MWLandscapeAutoMaterial/Meshes/Cover/SM_MWAM_StoneA",
    "MossMound_B": "/Game/MWLandscapeAutoMaterial/Meshes/Cover/SM_MWAM_StoneB",
    "MossMound_C": "/Game/MWLandscapeAutoMaterial/Meshes/Cover/SM_MWAM_StoneC",
    **{f"Fern_{c}": f"/Game/Frostscape/Meshes/SM_Fern_{c}" for c in "ABCD"},
    **{f"LushBush_{c}": f"/Game/Frostscape/Meshes/SM_Bush_{c}" for c in "ABCD"},
}

LUSH_BUSH_LEAVES: Dict[str, str] = {
    f"LushBush_{c}": f"/Game/Environment/Materials/Montana/MI_Montana_LushBush_{c}_Leaves"
    for c in "ABCD"
}

# Upgraded meshes for the 32 framing trees inside Outcrop_Spring (preserves tags & counts, removes HillTree_02/Hemlock)
SPRING_UPGRADES: Dict[str, Tuple[str, Dict[int, str], float]] = {
    "spruce": (
        "/Game/Environment/Montana/Trees/SM_Montana_Spruce_C",
        {0: "/Game/Environment/Montana/Trees/MI_Montana_Spruce_Bark_Moss"},
        0.72,
    ),
    "fir": (
        "/Game/Environment/Montana/Trees/SM_Montana_Pine_C",
        {0: "/Game/Environment/Montana/Trees/MI_Montana_Pine_Bark_Moss"},
        0.74,
    ),
    "broadleaf": (
        "/Game/Environment/Montana/Trees/SM_Montana_BlackAlder_B",
        {0: "/Game/Environment/Montana/Trees/MI_Montana_Alder_Bark_Moss"},
        0.82,
    ),
}


def load_manifest() -> dict:
    path = OUT / "montana_forest.json"
    require(path.exists(), f"Missing {path} — run montana_forest.py first")
    return json.loads(path.read_text())


def build_material_overrides(mesh: ue.StaticMesh, overrides: Dict[int, str]) -> List[ue.MaterialInterface]:
    mats = [slot.material_interface for slot in mesh.get_editor_property("static_materials")]
    for idx, mpath in overrides.items():
        mat = ue.load_asset(mpath)
        require(mat is not None, f"Missing material {mpath}")
        if idx < len(mats):
            mats[idx] = mat
    return mats


def load_species_assets(manifest: dict) -> List[Tuple[str, ue.StaticMesh, List[ue.MaterialInterface], int]]:
    sm_sub = ue.get_editor_subsystem(ue.StaticMeshEditorSubsystem)
    loaded = []
    for sp in manifest["species"]:
        mesh = ue.load_asset(sp["mesh"])
        require(mesh is not None, f"Missing tree mesh {sp['mesh']}")
        coll = sm_sub.get_simple_collision_count(mesh) + sm_sub.get_convex_collision_count(mesh)
        require(coll > 0, f"Tree mesh has zero collision: {sp['mesh']}")
        ov_dict = {int(k): v for k, v in sp["materials"].items()}
        mats = build_material_overrides(mesh, ov_dict)
        loaded.append((sp["name"], mesh, mats, int(sp["cull_end_cm"])))
    return loaded


def _detail_materials(bucket: str, mesh: ue.StaticMesh) -> List[ue.MaterialInterface]:
    if bucket.startswith("MossMound_"):
        mat = ue.load_asset(MOSS_MOUND_MAT)
        require(mat is not None, f"Missing {MOSS_MOUND_MAT}")
        return [mat for _ in mesh.get_editor_property("static_materials")]
    if bucket.startswith("LushBush_"):
        mats = [slot.material_interface for slot in mesh.get_editor_property("static_materials")]
        leaf_mat = ue.load_asset(LUSH_BUSH_LEAVES[bucket])
        hide_mat = ue.load_asset(HIDE_SNOW_MAT)
        require(leaf_mat is not None and hide_mat is not None, f"Missing bush mats for {bucket}")
        for i, m in enumerate(mats):
            if not m:
                continue
            nm = m.get_name()
            if "Leaves" in nm:
                mats[i] = leaf_mat
            elif "HiddenSnowMask" in nm:
                mats[i] = hide_mat
        return mats
    return summer_materials(mesh)


def apply_biomes_and_spring(save: bool = True) -> dict:
    """Reimport updated T_BigHoleBiomes.png, flush grass maps, and upgrade Outcrop_Spring trees."""
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    require(world is not None and world.get_path_name().split(".")[0] == MAP, "Open L_BigHole_32km outside PIE")
    manifest = load_manifest()
    biomes_png = OUT / "T_BigHoleBiomes.png"
    require(digest(biomes_png) == manifest["biomes_hash"], "Stale T_BigHoleBiomes.png")

    biomes_tex = import_mask_texture(biomes_png, FOLDER, "T_BigHoleBiomes", no_mips=True)
    ue.SystemLibrary.execute_console_command(world, "grass.FlushCache")

    descs = WP.get_actor_descs()
    spring_guids = [d.guid for d in descs if str(d.label) == "Outcrop_Spring"]
    upgraded_spring = {}
    if spring_guids:
        WP.load_actors(spring_guids)
        actors_sub = ue.get_editor_subsystem(ue.EditorActorSubsystem)
        for a in actors_sub.get_all_level_actors():
            if a.get_actor_label() != "Outcrop_Spring":
                continue
            a.modify()
            for c in a.get_components_by_class(HISM):
                tags = [str(t) for t in c.get_editor_property("component_tags")]
                if not tags or tags[0] not in SPRING_UPGRADES:
                    continue
                tag = tags[0]
                mesh_path, mat_ov, scale_mult = SPRING_UPGRADES[tag]
                cur_sm = c.get_editor_property("static_mesh")
                new_sm = ue.load_asset(mesh_path)
                require(new_sm is not None, f"Missing {mesh_path}")
                # Idempotent: only rescale instances if upgrading from a legacy mesh
                was_legacy = cur_sm is None or cur_sm.get_path_name().split(".")[0] != mesh_path
                c.modify()
                c.set_static_mesh(new_sm)
                props(
                    c,
                    override_materials=build_material_overrides(new_sm, mat_ov),
                    receives_decals=True,
                    visible_in_ray_tracing=False,
                    affect_distance_field_lighting=False,
                )
                c.set_collision_profile_name("BlockAll")
                if was_legacy:
                    cnt = c.get_instance_count()
                    new_tfs = []
                    for idx in range(cnt):
                        tf = c.get_instance_transform(idx, True)
                        tf.scale3d = ue.Vector(
                            tf.scale3d.x * scale_mult,
                            tf.scale3d.y * scale_mult,
                            tf.scale3d.z * scale_mult,
                        )
                        new_tfs.append(tf)
                    c.clear_instances()
                    c.add_instances(new_tfs, False, True, False)
                upgraded_spring[tag] = c.get_instance_count()

    saved = 0
    if save:
        io = ue.EditorLoadingAndSavingUtils
        dirty = [
            p for p in list(io.get_dirty_content_packages()) + list(io.get_dirty_map_packages())
            if p.get_name() == BIOMES_TEX or "/__ExternalActors__/" in p.get_name()
        ]
        if dirty:
            require(io.save_packages(dirty, True), "Failed saving biomes / Outcrop_Spring")
            saved = len(dirty)

    return {"biomes_saved": biomes_tex.get_path_name(), "upgraded_spring": upgraded_spring, "saved_packages": saved}


def _configure_tree_hism(actor: ue.Actor, name: str, mesh: ue.StaticMesh, mats: List[ue.MaterialInterface], far: int) -> ue.HierarchicalInstancedStaticMeshComponent:
    c = component(actor, HISM)
    c.set_mobility(ue.ComponentMobility.STATIC)
    c.set_static_mesh(mesh)
    props(
        c,
        override_materials=mats,
        component_tags=[name],
        generate_overlap_events=False,
        visible_in_ray_tracing=False,
        affect_distance_field_lighting=False,
        receives_decals=True,
        shadow_cache_invalidation_behavior=ue.ShadowCacheInvalidationBehavior.STATIC,
        world_position_offset_disable_distance=4200,
    )
    c.set_collision_profile_name("BlockAll")
    c.set_cull_distances(int(0.83 * far), far)
    return c


def apply_woodland_range(start_idx: int, end_idx: int, chunk_size: int = 16, skip_matching: bool = True) -> dict:
    """Replace or spawn Woodland_<row>_<col> actors for sorted keys[start_idx:end_idx].

    Saves dirty external actor packages and unloads actors every `chunk_size` cells to keep RAM low.
    """
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    require(world is not None and world.get_path_name().split(".")[0] == MAP, "Open L_BigHole_32km outside PIE")
    manifest = load_manifest()
    species = load_species_assets(manifest)
    all_keys = sorted(manifest["tiles"].keys())
    target_keys = all_keys[start_idx:end_idx]

    actors_sub = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    io = ue.EditorLoadingAndSavingUtils
    ext_prefix = MAP.replace("/Game/", "/Game/__ExternalActors__/") + "/"

    # Build lookup of existing Woodland_* descriptors
    descs = WP.get_actor_descs()
    existing_by_key = {
        str(d.label)[len(PREFIX_WOOD):]: d
        for d in descs
        if str(d.label).startswith(PREFIX_WOOD)
    }

    # On the first batch (start_idx == 0), also delete any stale Woodland_* actor not in the new manifest
    removed_stale = 0
    if start_idx == 0:
        stale_keys = sorted(set(existing_by_key.keys()) - set(all_keys))
        if stale_keys:
            stale_guids = [existing_by_key[k].guid for k in stale_keys]
            WP.load_actors(stale_guids)
            for a in list(actors_sub.get_all_level_actors()):
                lbl = a.get_actor_label()
                if lbl.startswith(PREFIX_WOOD) and lbl[len(PREFIX_WOOD):] in stale_keys:
                    actors_sub.destroy_actor(a)
                    removed_stale += 1

    updated = 0
    skipped = 0
    total_trees = 0

    for offset in range(0, len(target_keys), chunk_size):
        chunk = target_keys[offset : offset + chunk_size]
        load_guids = [existing_by_key[k].guid for k in chunk if k in existing_by_key]
        if load_guids:
            WP.load_actors(load_guids)

        loaded_map = {
            a.get_actor_label(): a
            for a in actors_sub.get_all_level_actors()
            if a.get_actor_label().startswith(PREFIX_WOOD)
        }

        touched_actors: List[ue.Actor] = []
        for key in chunk:
            _, stamp = manifest["tiles"][key]
            bin_path = OUT / f"{key}.bin"
            require(digest(bin_path) == stamp, f"Corrupt/stale {bin_path}")
            label = PREFIX_WOOD + key
            old_actor = loaded_map.get(label)

            if old_actor is not None and skip_matching:
                tags = list(map(str, old_actor.get_editor_property("tags")))
                if len(tags) >= 3 and tags[0] == "MontanaForestV2" and tags[1] == stamp:
                    skipped += 1
                    total_trees += int(tags[2])
                    continue

            if old_actor is not None:
                actors_sub.destroy_actor(old_actor)

            ry, rx = map(int, key.split("_"))
            center = ue.Vector((rx - 15.5) * 100000.0, (ry - 15.5) * 100000.0, 100000.0)
            actor = actors_sub.spawn_actor_from_class(ue.Actor, center)
            actor.set_actor_label(label)
            if not actor.root_component:
                component(actor, ue.SceneComponent)
            actor.set_actor_location(center, False, True)
            actor.root_component.set_mobility(ue.ComponentMobility.STATIC)
            props(actor, runtime_grid="Forest", enable_auto_lod_generation=False)

            parts = [_configure_tree_hism(actor, nm, sm, mats, far) for nm, sm, mats, far in species]
            kept = TOOLS.bake_forest_cell(bin_path.as_posix(), parts)
            require(kept > 0 and kept == sum(c.get_instance_count() for c in parts), f"{key} bake failed ({kept})")
            props(actor, tags=["MontanaForestV2", stamp, str(kept)])
            touched_actors.append(actor)
            updated += 1
            total_trees += kept

        dirty_pkgs = [
            p for p in list(io.get_dirty_content_packages()) + list(io.get_dirty_map_packages())
            if p.get_name().startswith(ext_prefix)
        ]
        if dirty_pkgs:
            require(io.save_packages(dirty_pkgs, True), f"Save failed on woodland chunk {offset}")

        # Unload all actors in this chunk to keep editor RAM flat!
        fresh_descs = {
            str(d.label): d.guid
            for d in WP.get_actor_descs()
            if str(d.label).startswith(PREFIX_WOOD)
        }
        unload_guids = [fresh_descs[PREFIX_WOOD + k] for k in chunk if (PREFIX_WOOD + k) in fresh_descs]
        if unload_guids:
            WP.unload_actors(unload_guids)
        ue.SystemLibrary.collect_garbage()

    return {
        "range": [start_idx, min(end_idx, len(all_keys))],
        "total_keys": len(all_keys),
        "updated": updated,
        "skipped": skipped,
        "removed_stale": removed_stale,
        "trees_in_range": total_trees,
    }


def _configure_detail_hism(comp: ue.HierarchicalInstancedStaticMeshComponent, bucket: str, rows: List[List[float]]) -> None:
    mesh_path = DETAIL_MESHES[bucket]
    mesh = ue.load_asset(mesh_path)
    require(mesh is not None, f"Missing detail mesh {mesh_path}")
    comp.set_mobility(ue.ComponentMobility.STATIC)
    comp.set_static_mesh(mesh)
    mats = _detail_materials(bucket, mesh)
    if mats:
        props(comp, override_materials=mats)
    props(
        comp,
        component_tags=[bucket],
        generate_overlap_events=False,
        affect_distance_field_lighting=False,
        shadow_cache_invalidation_behavior=ue.ShadowCacheInvalidationBehavior.STATIC,
    )

    cat = bucket.split("_")[0]
    if cat == "Stump":
        comp.set_collision_profile_name("BlockAll")
        props(comp, cast_shadow=True, receives_decals=True, visible_in_ray_tracing=False)
        comp.set_cull_distances(14000, 18000)
    elif cat == "FallenLog":
        comp.set_collision_profile_name("BlockAll")
        props(comp, cast_shadow=True, receives_decals=True, visible_in_ray_tracing=False)
        comp.set_cull_distances(16000, 20000)
    elif cat == "Branch":
        comp.set_collision_profile_name("NoCollision")
        comp.set_collision_enabled(ue.CollisionEnabled.NO_COLLISION)
        props(comp, cast_shadow=False, receives_decals=False, visible_in_ray_tracing=False)
        comp.set_cull_distances(5200, 7200)
    elif cat == "MossMound":
        comp.set_collision_profile_name("NoCollision")
        comp.set_collision_enabled(ue.CollisionEnabled.NO_COLLISION)
        props(comp, cast_shadow=False, receives_decals=True, visible_in_ray_tracing=False)
        comp.set_cull_distances(4000, 5800)
    elif cat == "Fern":
        comp.set_collision_profile_name("NoCollision")
        comp.set_collision_enabled(ue.CollisionEnabled.NO_COLLISION)
        props(comp, cast_shadow=False, receives_decals=False, visible_in_ray_tracing=False,
              world_position_offset_disable_distance=2600)
        comp.set_cull_distances(5000, 7200)
    elif cat == "LushBush":
        comp.set_collision_profile_name("NoCollision")
        comp.set_collision_enabled(ue.CollisionEnabled.NO_COLLISION)
        props(comp, cast_shadow=False, receives_decals=False, visible_in_ray_tracing=False,
              world_position_offset_disable_distance=4200)
        comp.set_cull_distances(10500, 13800)
    else:
        raise RuntimeError(f"Unknown forest detail bucket: {bucket}")

    transforms = [
        ue.Transform(
            location=ue.Vector(r[0], r[1], r[2]),
            rotation=ue.Rotator(pitch=r[4], yaw=r[3], roll=r[5]),
            scale=ue.Vector(r[6], r[7], r[8]),
        )
        for r in rows
    ]
    comp.add_instances(transforms, False, True, False)


def apply_detail_range(start_idx: int, end_idx: int, chunk_size: int = 16) -> dict:
    """Idempotently replace/spawn 2x2 km ForestDetail_<tj>_<ti> actors with HISMs & moss decals."""
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    require(world is not None and world.get_path_name().split(".")[0] == MAP, "Open L_BigHole_32km outside PIE")
    manifest = load_manifest()
    details_path = OUT / "forest_details.json"
    require(digest(details_path) == manifest["details_hash"], "Stale forest_details.json")
    detail_tiles: Dict[str, dict] = json.loads(details_path.read_text())

    decal_mat = ue.load_asset(MOSS_DECAL_MAT)
    require(decal_mat is not None, f"Missing {MOSS_DECAL_MAT}")

    all_keys = sorted(detail_tiles.keys())
    target_keys = all_keys[start_idx:end_idx]

    actors_sub = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    io = ue.EditorLoadingAndSavingUtils
    ext_prefix = MAP.replace("/Game/", "/Game/__ExternalActors__/") + "/"

    descs = WP.get_actor_descs()
    existing_by_key = {
        str(d.label)[len(PREFIX_DETAIL):]: d
        for d in descs
        if str(d.label).startswith(PREFIX_DETAIL)
    }

    removed_stale = 0
    if start_idx == 0:
        stale_keys = sorted(set(existing_by_key.keys()) - set(all_keys))
        if stale_keys:
            WP.load_actors([existing_by_key[k].guid for k in stale_keys])
            for a in list(actors_sub.get_all_level_actors()):
                lbl = a.get_actor_label()
                if lbl.startswith(PREFIX_DETAIL) and lbl[len(PREFIX_DETAIL):] in stale_keys:
                    actors_sub.destroy_actor(a)
                    removed_stale += 1

    spawned = 0
    total_inst = 0
    total_dec = 0

    for offset in range(0, len(target_keys), chunk_size):
        chunk = target_keys[offset : offset + chunk_size]
        load_guids = [existing_by_key[k].guid for k in chunk if k in existing_by_key]
        if load_guids:
            WP.load_actors(load_guids)

        for a in list(actors_sub.get_all_level_actors()):
            lbl = a.get_actor_label()
            if lbl.startswith(PREFIX_DETAIL) and lbl[len(PREFIX_DETAIL):] in chunk:
                actors_sub.destroy_actor(a)

        for key in chunk:
            td = detail_tiles[key]
            tj, ti = map(int, key.split("_"))
            center = ue.Vector((ti - 7.5) * 200000.0, (tj - 7.5) * 200000.0, 95000.0)
            actor = actors_sub.spawn_actor_from_class(ue.Actor, center)
            actor.set_actor_label(PREFIX_DETAIL + key)
            if not actor.root_component:
                component(actor, ue.SceneComponent)
            actor.set_actor_location(center, False, True)
            actor.root_component.set_mobility(ue.ComponentMobility.STATIC)
            props(actor, runtime_grid="Forest", enable_auto_lod_generation=False)

            for bucket, rows in sorted(td["instances"].items()):
                if not rows:
                    continue
                comp = component(actor, HISM)
                _configure_detail_hism(comp, bucket, rows)
                total_inst += len(rows)

            for drow in td["decals"]:
                dc = component(actor, ue.DecalComponent)
                dc.set_decal_material(decal_mat)
                dc.set_editor_property("decal_size", ue.Vector(drow[6], drow[7], drow[8]))
                dc.set_editor_property("fade_screen_size", 0.014)
                dc.set_world_location_and_rotation(
                    ue.Vector(drow[0], drow[1], drow[2]),
                    ue.Rotator(pitch=drow[3], yaw=drow[4], roll=drow[5]),
                    False,
                    True,
                )
                total_dec += 1

            props(actor, tags=["MontanaForestDetailV2", str(len(td["decals"]))])
            spawned += 1

        dirty_pkgs = [
            p for p in list(io.get_dirty_content_packages()) + list(io.get_dirty_map_packages())
            if p.get_name().startswith(ext_prefix)
        ]
        if dirty_pkgs:
            require(io.save_packages(dirty_pkgs, True), f"Save failed on detail chunk {offset}")

        fresh_descs = {
            str(d.label): d.guid
            for d in WP.get_actor_descs()
            if str(d.label).startswith(PREFIX_DETAIL)
        }
        unload_guids = [fresh_descs[PREFIX_DETAIL + k] for k in chunk if (PREFIX_DETAIL + k) in fresh_descs]
        if unload_guids:
            WP.unload_actors(unload_guids)
        ue.SystemLibrary.collect_garbage()

    return {
        "range": [start_idx, min(end_idx, len(all_keys))],
        "total_keys": len(all_keys),
        "spawned": spawned,
        "removed_stale": removed_stale,
        "instances": total_inst,
        "decals": total_dec,
    }


def verify_all(sample_woodlands: int = 12, sample_details: int = 8) -> dict:
    """Verify saved Montana forest actors, zero HillTree_02/Hemlock, moss decals, and collisions."""
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    require(world is not None and world.get_path_name().split(".")[0] == MAP, "Open L_BigHole_32km outside PIE")

    manifest = load_manifest()
    detail_tiles = json.loads((OUT / "forest_details.json").read_text())

    for asset_path in (
        BIOMES_TEX,
        MOSS_DECAL_MAT,
        MOSS_MOUND_MAT,
        "/Game/Environment/Montana/Trees/M_Montana_TreeBark_Moss",
        "/Game/Environment/Montana/Trees/MI_Montana_Aspen_Foliage",
        "/Game/Environment/Montana/Trees/MI_Montana_Larch_Foliage",
    ):
        require(ASSETS.does_asset_exist(asset_path), f"Missing asset {asset_path}")

    descs = {str(d.label): d for d in WP.get_actor_descs()}
    expected_wood = {PREFIX_WOOD + k for k in manifest["tiles"]}
    found_wood = {lbl for lbl in descs if lbl.startswith(PREFIX_WOOD)}
    require(found_wood == expected_wood, f"Woodland count mismatch: {len(found_wood)} vs {len(expected_wood)}")

    expected_det = {PREFIX_DETAIL + k for k in detail_tiles}
    found_det = {lbl for lbl in descs if lbl.startswith(PREFIX_DETAIL)}
    require(found_det == expected_det, f"ForestDetail count mismatch: {len(found_det)} vs {len(expected_det)}")
    require("BigHole_Spring" in descs and "BigHole_Falls" in descs and "Outcrop_Spring" in descs, "Missing Vistas/Falls")

    # Verify Outcrop_Spring has ZERO HillTree_02 or SM_Hemlock
    WP.load_actors([descs["Outcrop_Spring"].guid])
    actors_sub = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    spring_actor = next(a for a in actors_sub.get_all_level_actors() if a.get_actor_label() == "Outcrop_Spring")
    for c in spring_actor.get_components_by_class(HISM):
        sm = c.get_editor_property("static_mesh")
        if sm:
            nm = sm.get_name()
            require("HillTree" not in nm and "Hemlock" not in nm, f"Legacy tree still on Outcrop_Spring: {nm}")
    WP.unload_actors([descs["Outcrop_Spring"].guid])

    # Sample Woodland_* cells across the entire 32x32 km map (including valley & hills)
    sorted_wood = sorted(expected_wood)
    step_w = max(1, len(sorted_wood) // sample_woodlands)
    pick_wood = sorted_wood[::step_w][:sample_woodlands]
    for hero in ("Woodland_15_19", "Woodland_15_20", "Woodland_16_19", "Woodland_14_19"):
        if hero in expected_wood and hero not in pick_wood:
            pick_wood.append(hero)

    WP.load_actors([descs[lbl].guid for lbl in pick_wood])
    by_lbl = {a.get_actor_label(): a for a in actors_sub.get_all_level_actors()}
    expected_names = [s["name"] for s in manifest["species"]]
    sampled_trees = 0
    for lbl in pick_wood:
        a = by_lbl[lbl]
        key = lbl[len(PREFIX_WOOD):]
        tags = list(map(str, a.get_editor_property("tags")))
        require(tags[:2] == ["MontanaForestV2", manifest["tiles"][key][1]], f"Stale woodland tag on {lbl}")
        parts = a.get_components_by_class(HISM)
        require(len(parts) == len(expected_names), f"Expected {len(expected_names)} species on {lbl}, got {len(parts)}")
        tot = 0
        for c in parts:
            sm = c.get_editor_property("static_mesh")
            require(sm is not None and sm.get_name().startswith("SM_Montana_"), f"Unexpected mesh {sm} on {lbl}")
            require(c.get_collision_enabled() != ue.CollisionEnabled.NO_COLLISION, f"No trunk collision on {lbl}")
            require(c.get_editor_property("receives_decals"), f"receives_decals False on {lbl}")
            tot += c.get_instance_count()
        require(tot == int(tags[2]) and tot > 0, f"Tree count mismatch on {lbl}")
        sampled_trees += tot
    WP.unload_actors([descs[lbl].guid for lbl in pick_wood])

    # Sample ForestDetail_* cells
    sorted_det = sorted(expected_det)
    step_d = max(1, len(sorted_det) // sample_details)
    pick_det = sorted_det[::step_d][:sample_details]
    for hero_d in ("ForestDetail_07_09", "ForestDetail_07_10", "ForestDetail_08_09"):
        if hero_d in expected_det and hero_d not in pick_det:
            pick_det.append(hero_d)

    WP.load_actors([descs[lbl].guid for lbl in pick_det])
    by_lbl = {a.get_actor_label(): a for a in actors_sub.get_all_level_actors()}
    sampled_details = 0
    sampled_decals = 0
    for lbl in pick_det:
        a = by_lbl[lbl]
        key = lbl[len(PREFIX_DETAIL):]
        td = detail_tiles[key]
        exp_inst = {bk: len(rows) for bk, rows in td["instances"].items() if rows}
        act_inst = {}
        for c in a.get_components_by_class(HISM):
            bk = str(c.get_editor_property("component_tags")[0])
            act_inst[bk] = c.get_instance_count()
            cat = bk.split("_")[0]
            if cat in ("Stump", "FallenLog"):
                require(c.get_collision_enabled() != ue.CollisionEnabled.NO_COLLISION, f"{lbl}/{bk} missing collision")
                require(c.get_editor_property("receives_decals"), f"{lbl}/{bk} receives_decals False")
            else:
                require(c.get_collision_enabled() == ue.CollisionEnabled.NO_COLLISION, f"{lbl}/{bk} must be NoCollision")
        require(act_inst == exp_inst, f"Detail count mismatch on {lbl}")
        decs = a.get_components_by_class(ue.DecalComponent)
        require(len(decs) == len(td["decals"]), f"Decal count mismatch on {lbl}: {len(decs)} vs {len(td['decals'])}")
        sampled_details += sum(act_inst.values())
        sampled_decals += len(decs)
    WP.unload_actors([descs[lbl].guid for lbl in pick_det])
    ue.SystemLibrary.collect_garbage()

    summary = dict(
        woodland_tiles=len(found_wood),
        detail_tiles=len(found_det),
        sampled_woodland_cells=len(pick_wood),
        sampled_trees=sampled_trees,
        sampled_detail_cells=len(pick_det),
        sampled_details=sampled_details,
        sampled_decals=sampled_decals,
        total_expected_decals=manifest["total_moss_decals"],
    )
    ue.log(f"[MontanaForest] VERIFY SUCCESS {json.dumps(summary)}")
    return summary


def run_cli() -> None:
    if os.getenv("HUNT_MONTANA_FOREST_VERIFY") == "1":
        verify_all()
        return

    cmd = ue.SystemLibrary.get_command_line()
    m = re.search(r"-MontanaForestBatch=(\d+)", cmd)
    batch = int(m[1]) if m else 1
    manifest = load_manifest()
    n_wood = len(manifest["tiles"])
    n_det = manifest["detail_tile_count"]

    wood_per_batch = 160
    wood_batches = (n_wood + wood_per_batch - 1) // wood_per_batch

    if batch == 1:
        res_b = apply_biomes_and_spring(save=True)
        ue.log(f"[MontanaForest] Biomes & Spring: {json.dumps(res_b)}")

    if batch <= wood_batches:
        s0 = (batch - 1) * wood_per_batch
        s1 = min(n_wood, batch * wood_per_batch)
        res = apply_woodland_range(s0, s1, chunk_size=16, skip_matching=True)
        ue.log(f"[MontanaForest] Woodland batch {batch}/{wood_batches}: {json.dumps(res)}")
        ue.log("[MontanaForest] MORE")
    else:
        d_idx = batch - wood_batches
        det_per_batch = 80
        det_batches = (n_det + det_per_batch - 1) // det_per_batch
        s0 = (d_idx - 1) * det_per_batch
        s1 = min(n_det, d_idx * det_per_batch)
        res = apply_detail_range(s0, s1, chunk_size=16)
        ue.log(f"[MontanaForest] Detail batch {d_idx}/{det_batches}: {json.dumps(res)}")
        if d_idx < det_batches:
            ue.log("[MontanaForest] MORE")

    ue.log("[MontanaForest] APPLY SUCCESS")


if __name__ == "__main__":
    run_cli()
