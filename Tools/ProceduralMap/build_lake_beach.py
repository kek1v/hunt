"""Fine-gravel lake bottom & smooth pebble-to-sand beach generator for Hunt (UE 5.9).

Samples the closed HuntWaterBodyLake shoreline spline, traces exact landscape
heights from HuntTerrain_Landscape, seamlessly yields to the river mouth opening,
and spawns a single clean actor `HuntLakePebbleBeach` with Nanite fine beach
pebbles and shallow-water gravel cobbles matching the shingle-to-sand-to-earth
shoreline transition.

Usage (inside Unreal Editor Python):
    import sys, importlib
    sys.path.insert(0, r"C:\\Users\\dadda\\Documents\\Unreal Projects\\hunt\\Tools\\ProceduralMap")
    import build_lake_beach
    importlib.reload(build_lake_beach)
    result = await build_lake_beach.build_lake_pebble_beach()
"""

from __future__ import annotations

import asyncio
import math
import random
from typing import Dict, List, Tuple

import unreal

ACTOR_LABEL = "HuntLakePebbleBeach"
DEFAULT_SEED = 841923

PEBBLE_MESHES: Tuple[str, ...] = (
    "/Game/RP_Vol_01/Mesh/SM_RP_Vol_01_01",
    "/Game/RP_Vol_01/Mesh/SM_RP_Vol_01_07",
    "/Game/RP_Vol_01/Mesh/SM_RP_Vol_01_08",
    "/Game/RP_Vol_01/Mesh/SM_RP_Vol_01_10",
    "/Game/RP_Vol_01/Mesh/SM_RP_Vol_01_12",
)

SMALL_COBBLE_MESHES: Tuple[str, ...] = (
    "/Game/Frostscape/Meshes/SM_Rock_A",
    "/Game/Frostscape/Meshes/SM_Rock_B",
    "/Game/Frostscape/Meshes/SM_Rock_D",
)

MAT_PEBBLE = {
    "wet": "/Game/Environment/Materials/RiverRocks/MI_RiverCobble_WetCharcoal",
    "slate": "/Game/Environment/Materials/RiverRocks/MI_RiverCobble_SlateMid",
    "light": "/Game/Environment/Materials/RiverRocks/MI_RiverCobble_GraniteLight",
    "warm": "/Game/Environment/Materials/RiverRocks/MI_RiverFrost_WeatheredWarm",
}
MAT_COBBLE = {
    "wet": "/Game/Environment/Materials/RiverRocks/MI_RiverFrost_WetCharcoal",
    "slate": "/Game/Environment/Materials/RiverRocks/MI_RiverFrost_SlateMid",
    "light": "/Game/Environment/Materials/RiverRocks/MI_RiverFrost_GraniteLight",
    "warm": "/Game/Environment/Materials/RiverRocks/MI_RiverFrost_WeatheredWarm",
}


def _clamp01(x: float) -> float:
    return 0.0 if x < 0.0 else (1.0 if x > 1.0 else x)


def _smoothstep(a: float, b: float, x: float) -> float:
    if a == b:
        return 0.0
    t = _clamp01((x - a) / (b - a))
    return t * t * (3.0 - 2.0 * t)


def _wave_noise(x: float, seed: float = 0.0) -> float:
    return (
        0.50 * math.sin(x * 0.0019 + seed)
        + 0.32 * math.sin(x * 0.0047 + seed * 1.6 + 1.1)
        + 0.18 * math.cos(x * 0.0113 - seed * 0.9 + 2.4)
    )


def _pick_beach_tone(gz: float, off: float, rng: random.Random) -> str:
    r = rng.random()
    if gz <= 10.0 or off <= 40.0:
        # Wet waterline & submerged fine lake pebbles: cool dark wet slate-gray
        return "wet" if r < 0.65 else "slate"
    elif gz <= 45.0 or off <= 220.0:
        # Damp lower pebble beach: cool pale gray + slate
        if r < 0.15:
            return "wet"
        elif r < 0.55:
            return "slate"
        elif r < 0.90:
            return "light"
        return "warm"
    else:
        # Dry upper pebble beach & sand transition: pale silver-gray & subtle warm-pebble gray (Image 1!)
        if r < 0.25:
            return "slate"
        elif r < 0.80:
            return "light"
        return "warm"


def _load_catalog() -> Dict[str, Tuple[unreal.StaticMesh, float, float, float]]:
    cat: Dict[str, Tuple[unreal.StaticMesh, float, float, float]] = {}
    for p in PEBBLE_MESHES + SMALL_COBBLE_MESHES:
        sm = unreal.load_asset(p)
        if not sm:
            continue
        bb = sm.get_bounding_box()
        dx = bb.max.x - bb.min.x
        dy = bb.max.y - bb.min.y
        dz = bb.max.z - bb.min.z
        cat[p] = (sm, max(1.0, 0.5 * (dx + dy)), bb.min.z, max(1.0, dz))
    return cat


async def build_lake_pebble_beach(seed: int = DEFAULT_SEED) -> Dict[str, object]:
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    world = unreal.EditorLevelLibrary.get_editor_world()

    lake_actor = None
    river_actor = None
    landscape = None
    old_beach = None
    for a in eas.get_all_level_actors():
        lbl = a.get_actor_label()
        if lbl == "HuntWaterBodyLake":
            lake_actor = a
        elif lbl == "HuntWaterBodyRiver":
            river_actor = a
        elif lbl == "HuntTerrain_Landscape":
            landscape = a
        elif lbl == ACTOR_LABEL:
            old_beach = a

    if not lake_actor or not landscape:
        raise RuntimeError("HuntWaterBodyLake or HuntTerrain_Landscape not found")
    if old_beach:
        eas.destroy_actor(old_beach)

    # Determine river mouth location & width so the lake beach blends seamlessly around the mouth opening
    mouth_x, mouth_y, mouth_hw = 28615.0, 68739.0, 2175.0
    if river_actor:
        rsc = river_actor.get_component_by_class(unreal.WaterSplineComponent)
        rwbc = river_actor.get_water_body_component()
        n_r = rsc.get_number_of_spline_points()
        mp = rsc.get_location_at_spline_point(n_r - 1, unreal.SplineCoordinateSpace.WORLD)
        mouth_x, mouth_y = mp.x, mp.y
        mouth_hw = rwbc.get_river_width_at_spline_input_key(float(n_r - 1)) * 0.5

    # Compute lake center & sample closed shoreline spline
    lsc = lake_actor.get_component_by_class(unreal.WaterSplineComponent)
    total_len = lsc.get_spline_length()
    step_cm = 180.0
    n_samples = int(total_len / step_cm)

    raw_pts = [
        lsc.get_location_at_distance_along_spline(i * step_cm, unreal.SplineCoordinateSpace.WORLD)
        for i in range(n_samples)
    ]
    center_x = sum(p.x for p in raw_pts) / float(n_samples)
    center_y = sum(p.y for p in raw_pts) / float(n_samples)

    samples: List[Dict[str, float]] = []
    for i in range(n_samples):
        s = i * step_cm
        p = raw_pts[i]
        tan = lsc.get_tangent_at_distance_along_spline(s, unreal.SplineCoordinateSpace.WORLD)
        tlen = math.hypot(tan.x, tan.y) or 1.0
        tx, ty = tan.x / tlen, tan.y / tlen
        # Ensure normal points strictly OUTWARD (away from lake center)
        nx, ny = -ty, tx
        if (p.x - center_x) * nx + (p.y - center_y) * ny < 0.0:
            nx, ny = -nx, -ny
        samples.append({"s": s, "x": p.x, "y": p.y, "nx": nx, "ny": ny})

    # Sample landscape heights across [-14m .. +16m] relative to shoreline spline
    obj_types = [unreal.ObjectTypeQuery.OBJECT_TYPE_QUERY1]
    off_min, off_max, off_step = -1400.0, 1600.0, 200.0
    offs = [off_min + k * off_step for k in range(int((off_max - off_min) / off_step) + 1)]
    grid: List[List[float]] = []
    wl_offs: List[float] = []

    trace_cnt = 0
    for sp in samples:
        row: List[float] = []
        wl = 0.0
        found_wl = False
        for off in offs:
            wx = sp["x"] + sp["nx"] * off
            wy = sp["y"] + sp["ny"] * off
            hits = unreal.SystemLibrary.line_trace_multi_for_objects(
                world,
                unreal.Vector(wx, wy, 2500.0),
                unreal.Vector(wx, wy, -1500.0),
                obj_types,
                False,
                [],
                unreal.DrawDebugTrace.NONE,
                True,
            )
            gz = -100.0
            if hits:
                for h in hits:
                    if h.to_tuple()[9] == landscape:
                        gz = h.to_tuple()[4].z
                        break
            row.append(gz)
            if not found_wl and gz >= -8.0:
                wl = off
                found_wl = True
            trace_cnt += 1
            if trace_cnt % 2500 == 0:
                await asyncio.sleep(0)
        grid.append(row)
        wl_offs.append(wl)

    # Smooth waterline offset circularly around closed loop
    smooth_wl: List[float] = []
    for i in range(n_samples):
        acc = 0.0
        for d in (-2, -1, 0, 1, 2):
            acc += wl_offs[(i + d) % n_samples]
        smooth_wl.append(acc / 5.0)

    def interp_z_slope(si_f: float, off: float) -> Tuple[float, float]:
        si_f = si_f % n_samples
        s0 = int(math.floor(si_f)) % n_samples
        s1 = (s0 + 1) % n_samples
        fs = si_f - math.floor(si_f)

        oi_f = max(0.0, min(float(len(offs) - 1), (off - off_min) / off_step))
        o0 = min(len(offs) - 2, int(math.floor(oi_f)))
        fo = oi_f - o0

        z00, z01 = grid[s0][o0], grid[s0][o0 + 1]
        z10, z11 = grid[s1][o0], grid[s1][o0 + 1]
        za = z00 + (z01 - z00) * fo
        zb = z10 + (z11 - z10) * fo
        z = za + (zb - za) * fs
        dz = ((z01 - z00) * (1.0 - fs) + (z11 - z10) * fs) / off_step
        return z, dz

    def eval_shore(s_pos: float) -> Tuple[float, float, float, float, float, float]:
        si_f = (s_pos % total_len) / step_cm
        s0 = int(math.floor(si_f)) % n_samples
        s1 = (s0 + 1) % n_samples
        f = si_f - math.floor(si_f)
        a, b = samples[s0], samples[s1]
        x = a["x"] + (b["x"] - a["x"]) * f
        y = a["y"] + (b["y"] - a["y"]) * f
        nx = a["nx"] + (b["nx"] - a["nx"]) * f
        ny = a["ny"] + (b["ny"] - a["ny"]) * f
        nlen = math.hypot(nx, ny) or 1.0
        wl = smooth_wl[s0] + (smooth_wl[s1] - smooth_wl[s0]) * f
        return si_f, x, y, nx / nlen, ny / nlen, wl

    catalog = _load_catalog()
    pebble_list = [p for p in PEBBLE_MESHES if p in catalog]
    cobble_list = [p for p in SMALL_COBBLE_MESHES if p in catalog]
    rng = random.Random(seed)
    buckets: Dict[Tuple[str, str, int], List[unreal.Transform]] = {}

    def push(mesh_path: str, tone: str, cull_dist: int, xf: unreal.Transform) -> None:
        mat_path = MAT_PEBBLE[tone] if mesh_path in PEBBLE_MESHES else MAT_COBBLE[tone]
        buckets.setdefault((mesh_path, mat_path, cull_dist), []).append(xf)

    def make_xf(wx: float, wy: float, gz: float, dz: float, mp: str, target_xy: float, z_asp: float, embed: float) -> unreal.Transform:
        _, xy_nat, min_z_nat, dz_nat = catalog[mp]
        s_xy = target_xy / xy_nat
        sx = s_xy * rng.uniform(0.82, 1.18)
        sy = s_xy * rng.uniform(0.82, 1.18)
        sz = s_xy * z_asp * rng.uniform(0.84, 1.16)
        z_place = gz - (min_z_nat + embed * dz_nat) * sz
        yaw = rng.uniform(0.0, 360.0)
        slope_deg = max(-22.0, min(22.0, math.degrees(math.atan(dz))))
        pitch = rng.uniform(-16.0, 16.0) + slope_deg * 0.25 * math.sin(math.radians(yaw))
        roll = rng.uniform(-16.0, 16.0) + slope_deg * 0.25 * math.cos(math.radians(yaw))
        return unreal.Transform(
            location=unreal.Vector(wx, wy, z_place),
            rotation=unreal.Rotator(pitch=pitch, yaw=yaw, roll=roll),
            scale=unreal.Vector(sx, sy, sz),
        )

    counts = {"shallow_fine_pebbles": 0, "pebble_beach": 0, "beach_sand_transition": 0}

    # -------------------------------------------------------------------------
    # ZONE 1: SHALLOW SUBMERGED FINE PEBBLE BED (-10.5m .. 0m into lake)
    # -------------------------------------------------------------------------
    s = 0.0
    row_i = 0
    while s < total_len:
        s_step = 58.0
        off_sp = 60.0
        n_rows = 17
        for ri in range(n_rows):
            frac_deep = ri / float(n_rows - 1)  # 0 at waterline -> 1 at 10.5m offshore
            keep = (1.0 - frac_deep) ** 1.10 * 0.94
            if rng.random() > keep:
                continue
            s_j = s + rng.uniform(-26.0, 26.0)
            si_f, cx, cy, nx, ny, wl = eval_shore(s_j)
            rel = -(ri * off_sp + rng.uniform(-26.0, 26.0))
            off = wl + rel
            wx = cx + nx * off
            wy = cy + ny * off

            # Yield smoothly inside the river mouth channel opening (already covered by river delta fan!)
            if math.hypot(wx - mouth_x, wy - mouth_y) < mouth_hw * 1.18:
                continue

            gz, dz = interp_z_slope(si_f, off)
            mp = rng.choice(pebble_list)
            target_xy = rng.uniform(16.0, 44.0) * (1.0 - 0.35 * frac_deep)
            tone = "wet" if rng.random() < 0.65 else "slate"
            push(mp, tone, 22000, make_xf(wx, wy, gz, dz, mp, target_xy, rng.uniform(0.36, 0.62), 0.48))
            counts["shallow_fine_pebbles"] += 1

        s += s_step
        row_i += 1
        if row_i % 120 == 0:
            await asyncio.sleep(0)

    # -------------------------------------------------------------------------
    # ZONE 2: MAIN PEBBLE / SHINGLE BEACH (0m .. +6.8m up lake shore, Image 1!)
    # -------------------------------------------------------------------------
    s = 0.0
    row_i = 0
    while s < total_len:
        s_step = 42.0
        off_sp = 44.0
        wobble = _wave_noise(s, 11.3) * 185.0
        max_b = 680.0 + wobble
        n_rows = max(6, int(max_b / off_sp))

        for ri in range(n_rows):
            s_j = s + rng.uniform(-20.0, 20.0)
            si_f, cx, cy, nx, ny, wl = eval_shore(s_j)
            rel = ri * off_sp + rng.uniform(-20.0, 20.0)
            if rel > max_b:
                continue
            off = wl + rel
            wx = cx + nx * off
            wy = cy + ny * off

            # Yield cleanly at river mouth opening
            d_mouth = math.hypot(wx - mouth_x, wy - mouth_y)
            if d_mouth < mouth_hw * 1.15:
                continue

            gz, dz = interp_z_slope(si_f, off)
            frac = _clamp01(rel / max(100.0, max_b))

            # Dense fine-to-medium shingle pebbles + occasional small beach cobbles right near waterline
            if rel < 160.0 and rng.random() < 0.09:
                mp = rng.choice(cobble_list)
                target_xy = rng.uniform(34.0, 66.0)
                cull = 26000
            else:
                mp = rng.choice(pebble_list)
                target_xy = rng.uniform(14.0, 40.0) * (1.06 - 0.28 * frac)
                cull = 20000

            tone = _pick_beach_tone(gz, rel, rng)
            push(mp, tone, cull, make_xf(wx, wy, gz, dz, mp, target_xy, rng.uniform(0.42, 0.72), 0.45))
            counts["pebble_beach"] += 1

        s += s_step
        row_i += 1
        if row_i % 120 == 0:
            await asyncio.sleep(0)

    # -------------------------------------------------------------------------
    # ZONE 3: SMOOTH PEBBLE -> SAND -> EARTH OUTER TRANSITION (+6.0m .. +13.8m)
    # -------------------------------------------------------------------------
    s = 0.0
    row_i = 0
    while s < total_len:
        s_step = 58.0
        off_sp = 60.0
        wobble = _wave_noise(s, 37.9) * 220.0
        t_start = 600.0 + wobble * 0.65
        t_end = 1380.0 + wobble
        n_rows = max(5, int((t_end - t_start) / off_sp))

        for ri in range(n_rows):
            frac = ri / max(1.0, float(n_rows - 1))
            keep = (1.0 - frac) ** 1.45 * 0.86
            if rng.random() > keep:
                continue
            s_j = s + rng.uniform(-26.0, 26.0)
            si_f, cx, cy, nx, ny, wl = eval_shore(s_j)
            rel = t_start + ri * off_sp + rng.uniform(-26.0, 26.0)
            off = wl + rel
            wx = cx + nx * off
            wy = cy + ny * off

            if math.hypot(wx - mouth_x, wy - mouth_y) < mouth_hw * 1.25:
                continue

            gz, dz = interp_z_slope(si_f, off)
            mp = rng.choice(pebble_list)
            target_xy = rng.uniform(12.0, 34.0) * (1.0 - 0.40 * frac)
            tone = _pick_beach_tone(gz, rel, rng)
            push(mp, tone, 18000, make_xf(wx, wy, gz, dz, mp, target_xy, rng.uniform(0.40, 0.68), 0.46))
            counts["beach_sand_transition"] += 1

        s += s_step
        row_i += 1
        if row_i % 120 == 0:
            await asyncio.sleep(0)

    # -------------------------------------------------------------------------
    # SPAWN SINGLE CLEAN ACTOR `HuntLakePebbleBeach` WITH NANITE ISMs
    # -------------------------------------------------------------------------
    beach_actor = eas.spawn_actor_from_class(unreal.Actor, unreal.Vector(0.0, 0.0, 0.0))
    beach_actor.set_actor_label(ACTOR_LABEL)

    sds = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    root_handle = sds.k2_gather_subobject_data_for_instance(beach_actor)[0]
    root_params = unreal.AddNewSubobjectParams()
    root_params.set_editor_property("parent_handle", root_handle)
    root_params.set_editor_property("new_class", unreal.SceneComponent)
    scene_root_handle, _ = sds.add_new_subobject(root_params)
    scene_root = unreal.SubobjectDataBlueprintFunctionLibrary.get_object(
        sds.k2_find_subobject_data_from_handle(scene_root_handle)
    )
    if scene_root:
        scene_root.set_editor_property("mobility", unreal.ComponentMobility.STATIC)

    mat_cache: Dict[str, unreal.MaterialInterface] = {}
    total_instances = 0
    comp_count = 0

    for (mesh_path, mat_path, cull_dist), transforms in buckets.items():
        if not transforms:
            continue
        sm = catalog[mesh_path][0]
        mat = mat_cache.get(mat_path)
        if mat is None:
            mat = unreal.load_asset(mat_path)
            mat_cache[mat_path] = mat

        ism_params = unreal.AddNewSubobjectParams()
        ism_params.set_editor_property("parent_handle", scene_root_handle)
        ism_params.set_editor_property("new_class", unreal.InstancedStaticMeshComponent)
        ism_handle, _ = sds.add_new_subobject(ism_params)
        ism = unreal.SubobjectDataBlueprintFunctionLibrary.get_object(
            sds.k2_find_subobject_data_from_handle(ism_handle)
        )
        if not ism:
            continue

        ism.set_editor_property("mobility", unreal.ComponentMobility.STATIC)
        ism.set_static_mesh(sm)
        if mat:
            for slot in range(sm.get_num_sections(0)):
                ism.set_material(slot, mat)
        ism.set_editor_property("affect_distance_field_lighting", False)
        ism.set_editor_property("cast_shadow", True)
        if cull_dist > 0:
            ism.set_cull_distances(0, cull_dist)
        ism.set_collision_profile_name("NoCollision")
        ism.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
        ism.add_instances(transforms, False, True, False)

        total_instances += len(transforms)
        comp_count += 1
        if comp_count % 8 == 0:
            await asyncio.sleep(0)

    beach_actor.modify()
    return {
        "actor": ACTOR_LABEL,
        "ism_components": comp_count,
        "total_instances": total_instances,
        "counts": counts,
        "shore_samples": n_samples,
    }
