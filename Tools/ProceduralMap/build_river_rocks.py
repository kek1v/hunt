"""Maximally dense, photo-matched rocky riverbed, mouth & bank armor generator for Hunt (UE 5.9).

Reads the exact HuntWaterBodyRiver spline (centerline, width, depth, water Z),
samples exact terrain heights from HuntTerrain_Landscape along the full river
corridor + extended river mouth, and builds a single clean actor
`HuntRiverRockyArmor` populated with Nanite InstancedStaticMeshComponents.

Usage (inside Unreal Editor Python):
    import sys, importlib
    sys.path.insert(0, r"C:\\Users\\dadda\\Documents\\Unreal Projects\\hunt\\Tools\\ProceduralMap")
    import build_river_rocks
    importlib.reload(build_river_rocks)
    result = await build_river_rocks.build_river_rock_armor()
"""

from __future__ import annotations

import asyncio
import math
import random
from typing import Dict, List, Tuple

import unreal

ACTOR_LABEL = "HuntRiverRockyArmor"
DEFAULT_SEED = 509421

# 100% Nanite-enabled angular rock meshes across 3 structural scales
SIMPLE_ROCK_MESHES: Tuple[str, ...] = (
    "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_02A",
    "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_03A",
    "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_04A",
    "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_05A",
    "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_06A",
    "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_07A",
    "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_08A",
    "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_09A",
    "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_10A",
    "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_11A",
    "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_16A",
    "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_17A",
    "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_18A",
    "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_19A",
    "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_20A",
)

FROST_ROCK_MESHES: Tuple[str, ...] = (
    "/Game/Frostscape/Meshes/SM_Rock_A",
    "/Game/Frostscape/Meshes/SM_Rock_B",
    "/Game/Frostscape/Meshes/SM_Rock_C",
    "/Game/Frostscape/Meshes/SM_Rock_D",
    "/Game/Frostscape/Meshes/SM_Rock_E",
    "/Game/Frostscape/Meshes/SM_Rock_F",
)

COBBLE_MESHES: Tuple[str, ...] = (
    "/Game/RP_Vol_01/Mesh/SM_RP_Vol_01_01",
    "/Game/RP_Vol_01/Mesh/SM_RP_Vol_01_07",
    "/Game/RP_Vol_01/Mesh/SM_RP_Vol_01_08",
    "/Game/RP_Vol_01/Mesh/SM_RP_Vol_01_10",
    "/Game/RP_Vol_01/Mesh/SM_RP_Vol_01_12",
)

# Photo-matched Material Instances created in /Game/Environment/Materials/RiverRocks/
MAT_SIMPLE = {
    "wet": "/Game/Environment/Materials/RiverRocks/MI_RiverSimple_WetCharcoal",
    "slate": "/Game/Environment/Materials/RiverRocks/MI_RiverSimple_SlateMid",
    "light": "/Game/Environment/Materials/RiverRocks/MI_RiverSimple_GraniteLight",
    "warm": "/Game/Environment/Materials/RiverRocks/MI_RiverSimple_WeatheredWarm",
}
MAT_FROST = {
    "wet": "/Game/Environment/Materials/RiverRocks/MI_RiverFrost_WetCharcoal",
    "slate": "/Game/Environment/Materials/RiverRocks/MI_RiverFrost_SlateMid",
    "light": "/Game/Environment/Materials/RiverRocks/MI_RiverFrost_GraniteLight",
    "warm": "/Game/Environment/Materials/RiverRocks/MI_RiverFrost_WeatheredWarm",
}
MAT_COBBLE = {
    "wet": "/Game/Environment/Materials/RiverRocks/MI_RiverCobble_WetCharcoal",
    "slate": "/Game/Environment/Materials/RiverRocks/MI_RiverCobble_SlateMid",
    "light": "/Game/Environment/Materials/RiverRocks/MI_RiverCobble_GraniteLight",
    "warm": "/Game/Environment/Materials/RiverRocks/MI_RiverCobble_SlateMid",
}


def _clamp01(x: float) -> float:
    return 0.0 if x < 0.0 else (1.0 if x > 1.0 else x)


def _smoothstep(a: float, b: float, x: float) -> float:
    if a == b:
        return 0.0
    t = _clamp01((x - a) / (b - a))
    return t * t * (3.0 - 2.0 * t)


def _hash_noise_1d(x: float, seed: float = 0.0) -> float:
    return (
        0.52 * math.sin(x * 0.0023 + seed)
        + 0.31 * math.sin(x * 0.0061 + seed * 1.7 + 1.3)
        + 0.17 * math.cos(x * 0.0137 - seed * 0.8 + 2.6)
    )


def _pick_tone(h_above_water: float, edge_off: float, rng: random.Random) -> str:
    """Photo-matched stone color stratification by height above water (cm) and waterline offset."""
    r = rng.random()
    if h_above_water <= 28.0 or edge_off <= 35.0:
        # Submerged riverbed & wet waterline splash zone: dark wet charcoal-slate
        return "wet" if r < 0.80 else "slate"
    elif h_above_water <= 82.0 or edge_off <= 165.0:
        # Lower bank damp transition: cool slate + dark charcoal + light granite
        if r < 0.22:
            return "wet"
        elif r < 0.72:
            return "slate"
        elif r < 0.93:
            return "light"
        return "warm"
    else:
        # Dry sunlit mid & upper bank riprap/talus: predominantly light weathered silver-gray & cool slate
        if r < 0.06:
            return "wet"
        elif r < 0.42:
            return "slate"
        elif r < 0.88:
            return "light"
        return "warm"


def _find_waterline_offsets(
    grid: List[List[float]],
    lat_offsets: List[float],
    lat_step_cm: float,
    samples: List[Dict[str, float]],
) -> List[Tuple[float, float]]:
    """Find true physical left/right waterline lateral distances (cm) where terrain meets water Z."""
    raw_wl: List[Tuple[float, float]] = []
    n_l = len(lat_offsets)
    lat0 = lat_offsets[0]
    center_idx = int(round((0.0 - lat0) / lat_step_cm))

    for si, sp in enumerate(samples):
        cz = max(sp["z"], 0.0)
        hw = sp["hw"]
        row = grid[si]
        # Default fallback near nominal half-width
        wl_neg = hw * 0.90
        wl_pos = hw * 0.90

        # Scan left (-lat) from center outward for ground_z >= cz - 4 cm (exact physical waterline!)
        for idx in range(center_idx, 1, -1):
            lat_abs = abs(lat_offsets[idx])
            if lat_abs < hw * 0.55:
                continue
            if lat_abs > hw * 1.12:
                break
            if row[idx] >= cz - 4.0:
                wl_neg = lat_abs
                break

        # Scan right (+lat) from center outward for ground_z >= cz - 4 cm
        for idx in range(center_idx, n_l - 1):
            lat_abs = abs(lat_offsets[idx])
            if lat_abs < hw * 0.55:
                continue
            if lat_abs > hw * 1.12:
                break
            if row[idx] >= cz - 4.0:
                wl_pos = lat_abs
                break

        # At the river mouth where lake water is flat at Z=0, keep waterline aligned with flared mouth edges
        if sp["u"] > 0.94:
            blend = _smoothstep(0.94, 1.0, sp["u"])
            wl_neg = wl_neg * (1.0 - blend) + hw * 0.95 * blend
            wl_pos = wl_pos * (1.0 - blend) + hw * 0.95 * blend

        raw_wl.append((wl_neg, wl_pos))

    # Smooth waterline along river (5-point moving average) to avoid single-grid-step jitter
    n = len(raw_wl)
    smooth_wl: List[Tuple[float, float]] = []
    for i in range(n):
        a = max(0, i - 2)
        b = min(n, i + 3)
        cnt = float(b - a)
        sn = sum(raw_wl[k][0] for k in range(a, b)) / cnt
        sp_v = sum(raw_wl[k][1] for k in range(a, b)) / cnt
        smooth_wl.append((sn, sp_v))
    return smooth_wl


def _load_mesh_catalog() -> Dict[str, Tuple[unreal.StaticMesh, float, float, float]]:
    """Load meshes and record (StaticMesh, xy_size_cm, min_z_cm, height_z_cm)."""
    catalog: Dict[str, Tuple[unreal.StaticMesh, float, float, float]] = {}
    for p in SIMPLE_ROCK_MESHES + FROST_ROCK_MESHES + COBBLE_MESHES:
        sm = unreal.load_asset(p)
        if not sm:
            continue
        bb = sm.get_bounding_box()
        dx = bb.max.x - bb.min.x
        dy = bb.max.y - bb.min.y
        dz = bb.max.z - bb.min.z
        xy = 0.5 * (dx + dy)
        catalog[p] = (sm, max(1.0, xy), bb.min.z, max(1.0, dz))
    return catalog


def _build_spline_samples(river_actor: unreal.Actor, step_cm: float = 200.0) -> List[Dict[str, float]]:
    """Sample HuntWaterBodyRiver spline densely + extend 24m smoothly into the river mouth."""
    wsc = river_actor.get_component_by_class(unreal.WaterSplineComponent)
    wbc = river_actor.get_water_body_component()
    total_len = wsc.get_spline_length()
    num_steps = int(total_len / step_cm) + 1

    samples: List[Dict[str, float]] = []
    for i in range(num_steps + 1):
        s = min(total_len, i * step_cm)
        loc = wsc.get_location_at_distance_along_spline(s, unreal.SplineCoordinateSpace.WORLD)
        tan = wsc.get_tangent_at_distance_along_spline(s, unreal.SplineCoordinateSpace.WORLD)
        tlen = math.hypot(tan.x, tan.y) or 1.0
        tx, ty = tan.x / tlen, tan.y / tlen
        nx, ny = -ty, tx

        input_key = wsc.get_input_key_value_at_distance_along_spline(s)
        width = wbc.get_river_width_at_spline_input_key(input_key)
        depth = wbc.get_river_depth_at_spline_input_key(input_key)
        u = s / total_len if total_len > 0.0 else 0.0

        samples.append({
            "s": s,
            "u": u,
            "x": loc.x,
            "y": loc.y,
            "z": loc.z,
            "tx": tx,
            "ty": ty,
            "nx": nx,
            "ny": ny,
            "hw": width * 0.5,
            "depth": depth,
            "is_mouth_ext": 0.0,
        })

    return samples


async def _sample_corridor_heights(
    world: unreal.World,
    landscape: unreal.Actor,
    samples: List[Dict[str, float]],
    lat_max_extra_cm: float = 1350.0,
    lat_step_cm: float = 200.0,
) -> Tuple[List[List[float]], List[float]]:
    """Sample exact landscape Z across the river corridor for fast bilinear interpolation."""
    obj_types = [unreal.ObjectTypeQuery.OBJECT_TYPE_QUERY1]  # WorldStatic
    # Lateral coordinate grid normalized around [-max_lat .. +max_lat] in cm
    max_hw = max(sp["hw"] for sp in samples)
    max_lat = max_hw + lat_max_extra_cm
    n_half = int(math.ceil(max_lat / lat_step_cm))
    lat_offsets = [i * lat_step_cm for i in range(-n_half, n_half + 1)]

    grid: List[List[float]] = []
    trace_count = 0

    for sp in samples:
        row: List[float] = []
        cx, cy, cz = sp["x"], sp["y"], sp["z"]
        nx, ny = sp["nx"], sp["ny"]
        active_limit = sp["hw"] + lat_max_extra_cm
        for lat in lat_offsets:
            if abs(lat) > active_limit + lat_step_cm:
                row.append(cz)
                continue
            wx = cx + nx * lat
            wy = cy + ny * lat
            start = unreal.Vector(wx, wy, cz + 6000.0)
            end = unreal.Vector(wx, wy, cz - 2500.0)
            hits = unreal.SystemLibrary.line_trace_multi_for_objects(
                world,
                start,
                end,
                obj_types,
                False,
                [],
                unreal.DrawDebugTrace.NONE,
                True,
            )
            gz = cz - sp["depth"] * 0.5
            if hits:
                for h in hits:
                    hit_actor = h.to_tuple()[9]
                    if hit_actor == landscape:
                        gz = h.to_tuple()[4].z
                        break
            row.append(gz)
            trace_count += 1
            if trace_count % 2500 == 0:
                await asyncio.sleep(0)
        grid.append(row)

    return grid, lat_offsets


def _interp_corridor_z_and_slope(
    grid: List[List[float]],
    lat_offsets: List[float],
    lat_step_cm: float,
    si_f: float,
    lat: float,
) -> Tuple[float, float]:
    """Bilinearly interpolate landscape Z and cross-river slope dz/dlat."""
    n_s = len(grid)
    n_l = len(lat_offsets)
    lat0 = lat_offsets[0]

    si_f = max(0.0, min(float(n_s - 1), si_f))
    s0 = min(n_s - 2, int(math.floor(si_f)))
    fs = si_f - s0

    li_f = (lat - lat0) / lat_step_cm
    li_f = max(0.0, min(float(n_l - 1), li_f))
    l0 = min(n_l - 2, int(math.floor(li_f)))
    fl = li_f - l0

    z00 = grid[s0][l0]
    z01 = grid[s0][l0 + 1]
    z10 = grid[s0 + 1][l0]
    z11 = grid[s0 + 1][l0 + 1]

    za = z00 + (z01 - z00) * fl
    zb = z10 + (z11 - z10) * fl
    z = za + (zb - za) * fs

    # Local cross-slope dz/dlat
    dz_dl_a = (z01 - z00) / lat_step_cm
    dz_dl_b = (z11 - z10) / lat_step_cm
    dz_dl = dz_dl_a + (dz_dl_b - dz_dl_a) * fs
    return z, dz_dl


def _make_rock_transform(
    wx: float,
    wy: float,
    ground_z: float,
    dz_dlat: float,
    nx: float,
    ny: float,
    mesh_info: Tuple[unreal.StaticMesh, float, float, float],
    target_xy_cm: float,
    z_aspect: float,
    embed_frac: float,
    rng: random.Random,
    tilt_deg: float = 16.0,
) -> unreal.Transform:
    _, xy_nat, min_z_nat, dz_nat = mesh_info
    s_xy = target_xy_cm / xy_nat
    sx = s_xy * rng.uniform(0.84, 1.18)
    sy = s_xy * rng.uniform(0.84, 1.18)
    sz = s_xy * z_aspect * rng.uniform(0.85, 1.15)

    # Exact grounded Z placement using mesh bounding box bottom & height
    z_place = ground_z - (min_z_nat + embed_frac * dz_nat) * sz

    yaw = rng.uniform(0.0, 360.0)
    # Subtle tilt aligned partially with embankment slope + organic random roll/pitch
    slope_deg = max(-28.0, min(28.0, math.degrees(math.atan(dz_dlat))))
    pitch = rng.uniform(-tilt_deg, tilt_deg) + slope_deg * 0.25 * math.sin(math.radians(yaw))
    roll = rng.uniform(-tilt_deg, tilt_deg) + slope_deg * 0.25 * math.cos(math.radians(yaw))

    loc = unreal.Vector(wx, wy, z_place)
    rot = unreal.Rotator(pitch=pitch, yaw=yaw, roll=roll)
    scl = unreal.Vector(sx, sy, sz)
    return unreal.Transform(location=loc, rotation=rot, scale=scl)


async def build_river_rock_armor(seed: int = DEFAULT_SEED) -> Dict[str, object]:
    """Generate and spawn maximally dense photo-matched rocky riverbed, mouth & banks."""
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    world = unreal.EditorLevelLibrary.get_editor_world()

    river_actor = None
    landscape = None
    old_armor = None
    for a in eas.get_all_level_actors():
        lbl = a.get_actor_label()
        if lbl == "HuntWaterBodyRiver":
            river_actor = a
        elif lbl == "HuntTerrain_Landscape":
            landscape = a
        elif lbl == ACTOR_LABEL:
            old_armor = a

    if not river_actor or not landscape:
        raise RuntimeError("HuntWaterBodyRiver or HuntTerrain_Landscape not found in active level")

    if old_armor:
        eas.destroy_actor(old_armor)

    catalog = _load_mesh_catalog()
    simple_list = [p for p in SIMPLE_ROCK_MESHES if p in catalog]
    frost_list = [p for p in FROST_ROCK_MESHES if p in catalog]
    cobble_list = [p for p in COBBLE_MESHES if p in catalog]
    bank_boulder_pool = simple_list + frost_list + frost_list  # rich angular variety

    step_cm = 200.0
    lat_step_cm = 180.0
    samples = _build_spline_samples(river_actor, step_cm=step_cm)
    grid, lat_offsets = await _sample_corridor_heights(
        world, landscape, samples, lat_max_extra_cm=2500.0, lat_step_cm=lat_step_cm
    )
    waterlines = _find_waterline_offsets(grid, lat_offsets, lat_step_cm, samples)

    total_s = samples[-1]["s"]
    rng = random.Random(seed)

    # Buckets: (mesh_path, mat_path, has_collision, cull_dist) -> List[unreal.Transform]
    buckets: Dict[Tuple[str, str, bool, int], List[unreal.Transform]] = {}

    def push(mesh_path: str, tone: str, has_collision: bool, cull_dist: int, xf: unreal.Transform) -> None:
        if mesh_path in SIMPLE_ROCK_MESHES:
            mat_path = MAT_SIMPLE[tone]
        elif mesh_path in FROST_ROCK_MESHES:
            mat_path = MAT_FROST[tone]
        else:
            mat_path = MAT_COBBLE[tone]
        buckets.setdefault((mesh_path, mat_path, has_collision, cull_dist), []).append(xf)

    def eval_sample(s_pos: float) -> Tuple[float, float, float, float, float, float, float, float, float, float]:
        si_f = max(0.0, min(float(len(samples) - 1), s_pos / step_cm))
        s0 = min(len(samples) - 2, int(math.floor(si_f)))
        f = si_f - s0
        a, b = samples[s0], samples[s0 + 1]
        cx = a["x"] + (b["x"] - a["x"]) * f
        cy = a["y"] + (b["y"] - a["y"]) * f
        cz = a["z"] + (b["z"] - a["z"]) * f
        nx = a["nx"] + (b["nx"] - a["nx"]) * f
        ny = a["ny"] + (b["ny"] - a["ny"]) * f
        nlen = math.hypot(nx, ny) or 1.0
        nx, ny = nx / nlen, ny / nlen
        hw = a["hw"] + (b["hw"] - a["hw"]) * f
        u = a["u"] + (b["u"] - a["u"]) * f
        wl_neg = waterlines[s0][0] + (waterlines[s0 + 1][0] - waterlines[s0][0]) * f
        wl_pos = waterlines[s0][1] + (waterlines[s0 + 1][1] - waterlines[s0][1]) * f
        return si_f, cx, cy, cz, nx, ny, hw, u, wl_neg, wl_pos

    counts_by_layer = {
        "riverbed_and_mouth_floor": 0,
        "waterline_anchors": 0,
        "main_bank_boulders": 0,
        "bank_gap_cobbles": 0,
        "upper_talus_and_pebbles": 0,
        "mouth_hero_boulders": 0,
        "mouth_delta_fan": 0,
    }

    # -------------------------------------------------------------------------
    # LAYER 1: SUBMERGED RIVERBED (Stops cleanly at mouth; Layer 6 fans smoothly into lake!)
    # -------------------------------------------------------------------------
    s = 60.0
    row_idx = 0
    while s < total_s - 250.0:
        si_f, cx, cy, cz, nx, ny, hw, u, wl_neg, wl_pos = eval_sample(s)
        is_mouth = u >= 0.86
        s_step = 115.0 if is_mouth else 140.0
        lat_spacing = 115.0 if is_mouth else 140.0
        lat_min = -wl_neg - 60.0
        lat_max = wl_pos + 60.0
        n_across = max(4, int((lat_max - lat_min) / lat_spacing))
        stagger = 0.5 * lat_spacing if (row_idx & 1) else 0.0

        # Smoothly feather density at the very end of Layer 1 so it blends invisibly into Layer 6 delta fan
        end_fade = 1.0 - _smoothstep(total_s - 900.0, total_s - 250.0, s)

        for j in range(n_across + 1):
            if end_fade < 0.99 and rng.random() > (0.35 + 0.65 * end_fade):
                continue
            lat = lat_min + j * lat_spacing + stagger + rng.uniform(-0.42 * lat_spacing, 0.42 * lat_spacing)
            if lat < lat_min or lat > lat_max:
                continue
            s_j = s + rng.uniform(-0.42 * s_step, 0.42 * s_step)
            si_j, cxj, cyj, czj, nxj, nyj, hwj, _, _, _ = eval_sample(s_j)
            gz, dz_dl = _interp_corridor_z_and_slope(grid, lat_offsets, lat_step_cm, si_j, lat)
            wx = cxj + nxj * lat
            wy = cyj + nyj * lat

            if rng.random() < 0.55:
                mp = rng.choice(cobble_list)
                target_xy = rng.uniform(90.0, 185.0)
                z_asp = rng.uniform(0.45, 0.72)
                cull = 30000
            else:
                mp = rng.choice(frost_list)
                target_xy = rng.uniform(110.0, 205.0)
                z_asp = rng.uniform(0.36, 0.58)
                cull = 38000

            tone = "wet" if rng.random() < 0.82 else "slate"
            xf = _make_rock_transform(wx, wy, gz, dz_dl, nxj, nyj, catalog[mp], target_xy, z_asp, 0.54, rng, tilt_deg=10.0)
            push(mp, tone, False, cull, xf)
            counts_by_layer["riverbed_and_mouth_floor"] += 1

        s += s_step
        row_idx += 1
        if row_idx % 80 == 0:
            await asyncio.sleep(0)

    # -------------------------------------------------------------------------
    # LAYER 2: WATERLINE JAGGED DARK-WET RIPRAP (Zero gap between water & rock!)
    # -------------------------------------------------------------------------
    s = 40.0
    row_idx = 0
    while s < total_s - 60.0:
        si_f, cx, cy, cz, nx, ny, hw, u, wl_neg, wl_pos = eval_sample(s)
        if u > 1.005:
            break
        mouth_boost = _smoothstep(0.84, 0.99, u)
        s_step = 242.0

        for side in (-1.0, 1.0):
            wobble = _hash_noise_1d(s, side * 13.7) * 125.0
            # Three interlocking stones spanning from -190cm inside water up to +240cm on shore!
            for sub in (0, 1, 2):
                if sub == 0:
                    edge_off = rng.uniform(-190.0, -40.0) + wobble * 0.6
                    target_xy = rng.uniform(85.0, 165.0) * (1.0 + 0.12 * mouth_boost)
                    z_asp = rng.uniform(0.50, 0.78)
                elif sub == 1:
                    edge_off = rng.uniform(-55.0, 95.0) + wobble
                    target_xy = rng.uniform(95.0, 185.0) * (1.0 + 0.14 * mouth_boost)
                    z_asp = rng.uniform(0.55, 0.85)
                else:
                    edge_off = rng.uniform(75.0, 250.0) + wobble * 0.8
                    target_xy = rng.uniform(85.0, 175.0) * (1.0 + 0.12 * mouth_boost)
                    z_asp = rng.uniform(0.58, 0.88)

                s_j = s + rng.uniform(-95.0, 95.0)
                si_j, cxj, cyj, czj, nxj, nyj, hwj, _, wln, wlp = eval_sample(s_j)
                wl = wln if side < 0.0 else wlp
                lat = side * (wl + edge_off)
                gz, dz_dl = _interp_corridor_z_and_slope(grid, lat_offsets, lat_step_cm, si_j, lat)
                wx = cxj + nxj * lat
                wy = cyj + nyj * lat

                h_above = gz - czj
                tone = _pick_tone(h_above, edge_off, rng)
                mp = rng.choice(bank_boulder_pool)
                xf = _make_rock_transform(wx, wy, gz, dz_dl, nxj, nyj, catalog[mp], target_xy, z_asp, 0.44, rng, tilt_deg=18.0)
                push(mp, tone, True, 0, xf)
                counts_by_layer["waterline_anchors"] += 1

        s += s_step
        row_idx += 1
        if row_idx % 120 == 0:
            await asyncio.sleep(0)

    # -------------------------------------------------------------------------
    # LAYER 3: MAXIMALLY DENSE WALL-TO-WALL BANK RIPRAP ARMOR (Both banks!)
    # -------------------------------------------------------------------------
    s = 40.0
    row_idx = 0
    while s < total_s - 80.0:
        si_f, cx, cy, cz, nx, ny, hw, u, wl_neg, wl_pos = eval_sample(s)
        if u > 1.004:
            break
        mouth_boost = _smoothstep(0.84, 0.99, u)
        # Wider natural riprap scatter belt (~10.5m along river, ~15m at mouth) & 50% sparser!
        belt_max = 1050.0 + 450.0 * mouth_boost
        s_step = 148.0
        lat_step = 148.0
        n_rows = int(belt_max / lat_step)

        for side in (-1.0, 1.0):
            outer_wobble = _hash_noise_1d(s, side * 31.4) * 280.0
            for r_i in range(n_rows):
                stagger = 0.5 * lat_step if ((row_idx + r_i) & 1) else 0.0
                edge_off = 50.0 + r_i * lat_step + stagger + rng.uniform(-68.0, 68.0)
                if edge_off > belt_max + outer_wobble:
                    continue
                t_bank = _clamp01(edge_off / belt_max)
                # Natural outward density taper so rocks spread smoothly wider without a hard edge
                if rng.random() > (0.88 - 0.50 * t_bank):
                    continue

                s_j = s + rng.uniform(-68.0, 68.0)
                si_j, cxj, cyj, czj, nxj, nyj, hwj, _, wln, wlp = eval_sample(s_j)
                wl = wln if side < 0.0 else wlp
                lat = side * (wl + edge_off)
                gz, dz_dl = _interp_corridor_z_and_slope(grid, lat_offsets, lat_step_cm, si_j, lat)
                wx = cxj + nxj * lat
                wy = cyj + nyj * lat

                h_above = gz - czj
                tone = _pick_tone(h_above, edge_off, rng)
                t_bank = _clamp01(edge_off / belt_max)
                # Mix of chunky angular riprap stones (0.70m - 1.55m, slightly smaller higher up like photo)
                target_xy = rng.uniform(72.0, 152.0) * (1.08 - 0.24 * t_bank)
                z_asp = rng.uniform(0.56, 0.90)

                mp = rng.choice(bank_boulder_pool)
                xf = _make_rock_transform(wx, wy, gz, dz_dl, nxj, nyj, catalog[mp], target_xy, z_asp, 0.43, rng, tilt_deg=20.0)
                push(mp, tone, True, 0, xf)
                counts_by_layer["main_bank_boulders"] += 1

        s += s_step
        row_idx += 1
        if row_idx % 80 == 0:
            await asyncio.sleep(0)

    # -------------------------------------------------------------------------
    # LAYER 4: ULTRA-DENSE BANK & WATERLINE GAP-FILLER COBBLES (Zero bare gaps!)
    # -------------------------------------------------------------------------
    s = 30.0
    row_idx = 0
    while s < total_s - 70.0:
        si_f, cx, cy, cz, nx, ny, hw, u, wl_neg, wl_pos = eval_sample(s)
        if u > 1.005:
            break
        mouth_boost = _smoothstep(0.84, 0.99, u)
        belt_min = -200.0
        belt_max = 1150.0 + 450.0 * mouth_boost
        s_step = 122.0
        lat_step = 122.0
        n_rows = int((belt_max - belt_min) / lat_step)

        for side in (-1.0, 1.0):
            outer_wobble = _hash_noise_1d(s, side * 53.1) * 280.0
            for r_i in range(n_rows):
                edge_off = belt_min + r_i * lat_step + rng.uniform(-56.0, 56.0)
                if edge_off > belt_max + outer_wobble:
                    continue
                t_cob = _clamp01((edge_off - belt_min) / (belt_max - belt_min))
                if rng.random() > (0.88 - 0.52 * t_cob):
                    continue
                s_j = s + rng.uniform(-56.0, 56.0)
                si_j, cxj, cyj, czj, nxj, nyj, hwj, _, wln, wlp = eval_sample(s_j)
                wl = wln if side < 0.0 else wlp
                lat = side * (wl + edge_off)
                gz, dz_dl = _interp_corridor_z_and_slope(grid, lat_offsets, lat_step_cm, si_j, lat)
                wx = cxj + nxj * lat
                wy = cyj + nyj * lat

                h_above = gz - czj
                tone = _pick_tone(h_above, edge_off, rng)
                mp = rng.choice(cobble_list)
                target_xy = rng.uniform(44.0, 102.0)
                z_asp = rng.uniform(0.65, 1.15)
                xf = _make_rock_transform(wx, wy, gz, dz_dl, nxj, nyj, catalog[mp], target_xy, z_asp, 0.36, rng, tilt_deg=24.0)
                push(mp, tone, False, 30000, xf)
                counts_by_layer["bank_gap_cobbles"] += 1

        s += s_step
        row_idx += 1
        if row_idx % 100 == 0:
            await asyncio.sleep(0)

    # -------------------------------------------------------------------------
    # LAYER 5: UPPER BANK TALUS & SMOOTH PEBBLE-TO-SAND FEATHERING (Both banks!)
    # -------------------------------------------------------------------------
    s = 60.0
    row_idx = 0
    while s < total_s - 90.0:
        si_f, cx, cy, cz, nx, ny, hw, u, wl_neg, wl_pos = eval_sample(s)
        mouth_boost = _smoothstep(0.84, 0.99, u)
        t_start = 920.0 + 360.0 * mouth_boost
        t_end = 1850.0 + 420.0 * mouth_boost
        s_step = 162.0
        lat_step = 162.0
        n_rows = int((t_end - t_start) / lat_step)

        for side in (-1.0, 1.0):
            outer_wobble = _hash_noise_1d(s, side * 71.9) * 320.0
            for r_i in range(n_rows):
                frac = r_i / max(1.0, float(n_rows - 1))
                # Smooth organic density fade out to ~18.5m from waterline
                keep_prob = (1.0 - frac) ** 1.35 * 0.72
                if rng.random() > keep_prob:
                    continue
                edge_off = t_start + r_i * lat_step + rng.uniform(-75.0, 75.0) + outer_wobble * 0.75
                if edge_off > t_end + outer_wobble:
                    continue
                s_j = s + rng.uniform(-75.0, 75.0)
                si_j, cxj, cyj, czj, nxj, nyj, hwj, _, wln, wlp = eval_sample(s_j)
                wl = wln if side < 0.0 else wlp
                lat = side * (wl + edge_off)
                gz, dz_dl = _interp_corridor_z_and_slope(grid, lat_offsets, lat_step_cm, si_j, lat)
                wx = cxj + nxj * lat
                wy = cyj + nyj * lat

                tone = _pick_tone(150.0, edge_off, rng)
                # Transition smoothly from medium talus rocks -> fine scattered pebbles over sand/earth!
                if frac < 0.38 and rng.random() < 0.55:
                    mp = rng.choice(frost_list + simple_list[:6])
                    target_xy = rng.uniform(52.0, 118.0) * (1.0 - 0.45 * frac)
                    cull = 0
                else:
                    mp = rng.choice(cobble_list)
                    target_xy = rng.uniform(22.0, 68.0) * (1.0 - 0.50 * frac)
                    cull = 22000

                xf = _make_rock_transform(wx, wy, gz, dz_dl, nxj, nyj, catalog[mp], target_xy, rng.uniform(0.48, 0.85), 0.46, rng, tilt_deg=20.0)
                push(mp, tone, False, cull, xf)
                counts_by_layer["upper_talus_and_pebbles"] += 1

        s += s_step
        row_idx += 1
        if row_idx % 100 == 0:
            await asyncio.sleep(0)

    # Helper for exact landscape Z trace at arbitrary world XY (for mouth boulders & organic lake delta fan!)
    obj_types = [unreal.ObjectTypeQuery.OBJECT_TYPE_QUERY1]

    def trace_landscape_z(wx: float, wy: float, ref_z: float = 0.0) -> float:
        hits = unreal.SystemLibrary.line_trace_multi_for_objects(
            world,
            unreal.Vector(wx, wy, ref_z + 2500.0),
            unreal.Vector(wx, wy, ref_z - 1500.0),
            obj_types,
            False,
            [],
            unreal.DrawDebugTrace.NONE,
            True,
        )
        if hits:
            for h in hits:
                if h.to_tuple()[9] == landscape:
                    return h.to_tuple()[4].z
        return ref_z - 100.0

    # -------------------------------------------------------------------------
    # LAYER 6: ORGANIC FAN-SHAPED RIVER-TO-LAKE DELTA (Zero straight/rectangular edge!)
    # -------------------------------------------------------------------------
    last_sp = samples[-1]
    mx, my = last_sp["x"], last_sp["y"]
    mtx, mty = last_sp["tx"], last_sp["ty"]
    mnx, mny = last_sp["nx"], last_sp["ny"]
    m_hw = last_sp["hw"]

    # Fan starts 9m upstream of mouth end and arcs organically 46m into the lake, flaring wide laterally
    fan_step = 74.0
    fwd_min, fwd_max = -900.0, 4600.0
    lat_span = m_hw * 1.65
    n_fwd = int((fwd_max - fwd_min) / fan_step)
    n_lat = int((2.0 * lat_span) / fan_step)

    trace_i = 0
    for fi in range(n_fwd + 1):
        fwd = fwd_min + fi * fan_step
        for li in range(n_lat + 1):
            stagger = 0.5 * fan_step if (fi & 1) else 0.0
            lat = -lat_span + li * fan_step + stagger + rng.uniform(-0.44 * fan_step, 0.44 * fan_step)
            fwd_j = fwd + rng.uniform(-0.44 * fan_step, 0.44 * fan_step)

            # Curved organic fan shape with multi-harmonic lobes (no straight lines or box corners!)
            ang = math.atan2(lat, max(100.0, fwd_j + 950.0))
            lobe_mod = 1.0 + 0.25 * math.sin(ang * 3.0 + 0.7) + 0.14 * math.cos(ang * 6.0 - 1.1) + 0.09 * math.sin(ang * 11.0 + 2.3)

            # Normalized elliptical distance from river mouth center
            fwd_eff = max(0.0, fwd_j + 350.0)
            r_fwd = fwd_eff / (4100.0 * lobe_mod)
            lat_limit = m_hw * (1.04 + 0.56 * _smoothstep(0.0, 1900.0, fwd_eff)) * lobe_mod
            r_lat = abs(lat) / max(400.0, lat_limit)
            d_norm = math.hypot(r_fwd, r_lat * 0.86)

            if d_norm > 1.02:
                continue

            keep_prob = (1.0 - _smoothstep(0.20, 1.02, d_norm)) ** 1.05
            if rng.random() > keep_prob:
                continue

            wx = mx + mtx * fwd_j + mnx * lat
            wy = my + mty * fwd_j + mny * lat
            gz = trace_landscape_z(wx, wy, 0.0)
            trace_i += 1
            if trace_i % 600 == 0:
                await asyncio.sleep(0)

            if gz > 40.0:
                continue

            # Scale shrinks organically from large river rocks near mouth -> medium cobbles -> tiny pebbles!
            if d_norm < 0.34:
                mp = rng.choice(frost_list + cobble_list)
                target_xy = rng.uniform(75.0, 155.0)
                z_asp = rng.uniform(0.36, 0.60)
                cull = 36000
            elif d_norm < 0.66:
                mp = rng.choice(cobble_list + frost_list[:3])
                target_xy = rng.uniform(36.0, 82.0)
                z_asp = rng.uniform(0.38, 0.64)
                cull = 28000
            else:
                mp = rng.choice(cobble_list)
                target_xy = rng.uniform(16.0, 40.0)
                z_asp = rng.uniform(0.40, 0.68)
                cull = 22000

            tone = "wet" if (gz < 5.0 and rng.random() < 0.68) else "slate"
            xf = _make_rock_transform(wx, wy, gz, 0.0, mnx, mny, catalog[mp], target_xy, z_asp, 0.54, rng, tilt_deg=11.0)
            push(mp, tone, False, cull, xf)
            counts_by_layer["mouth_delta_fan"] += 1

    # -------------------------------------------------------------------------
    # LAYER 7: PROMINENT LARGE BOULDERS AT RIVER-TO-LAKE MOUTH HEADLANDS!
    # -------------------------------------------------------------------------
    hero_pool = simple_list + [p for p in FROST_ROCK_MESHES if p.endswith(("SM_Rock_C", "SM_Rock_E", "SM_Rock_F"))]
    for side in (-1.0, 1.0):
        # 1. Monumental hero anchor boulders clearly framing BOTH mouth headlands & stepping into lake!
        for k in range(36):
            t_arc = k / 35.0
            fwd = -1600.0 + t_arc * 2400.0 + rng.uniform(-160.0, 160.0)
            flare_out = (t_arc ** 1.55) * 1650.0
            edge_spread = rng.uniform(-220.0, 480.0)
            lat = side * (m_hw * (0.86 + 0.14 * t_arc) + flare_out + edge_spread)

            wx = mx + mtx * fwd + mnx * lat
            wy = my + mty * fwd + mny * lat
            gz = trace_landscape_z(wx, wy, 0.0)

            peak = math.sin(math.pi * _clamp01((t_arc + 0.08) / 1.12))
            if k % 3 == 0:
                # Monumental sculptural boulders (2.8m - 5.2m wide, standing proud above water/bank!)
                target_xy = rng.uniform(280.0, 510.0) * (0.76 + 0.34 * peak)
                z_asp = rng.uniform(0.60, 0.88)
                embed = 0.34
            else:
                # Supporting large interlocking boulders (1.6m - 3.1m wide!)
                target_xy = rng.uniform(165.0, 310.0) * (0.72 + 0.34 * peak)
                z_asp = rng.uniform(0.56, 0.86)
                embed = 0.38

            tone = _pick_tone(gz + 30.0, max(0.0, edge_spread), rng)
            if gz < 8.0:
                tone = "slate" if rng.random() < 0.55 else "wet"
            mp = rng.choice(hero_pool)
            xf = _make_rock_transform(wx, wy, gz, 0.0, mnx, mny, catalog[mp], target_xy, z_asp, embed, rng, tilt_deg=12.0)
            push(mp, tone, True, 0, xf)
            counts_by_layer["mouth_hero_boulders"] += 1

        # 2. Smooth boulder-to-cobble-to-pebble transition flaring 34m outward along lake shore!
        for k in range(95):
            frac = rng.random()
            out_dist = 420.0 + frac * 3400.0
            fwd = 220.0 + (frac ** 0.85) * 780.0 + rng.uniform(-620.0, 620.0)
            lat = side * (m_hw + out_dist)
            wx = mx + mtx * fwd + mnx * lat
            wy = my + mty * fwd + mny * lat
            gz = trace_landscape_z(wx, wy, 0.0)
            if gz < -150.0 or gz > 220.0:
                continue

            # Shrinks smoothly from 2.2m near mouth boulders -> 0.28m merging into lake pebble beach!
            target_xy = rng.uniform(32.0, 210.0) * ((1.0 - frac) ** 1.15 * 0.82 + 0.18)
            mp = rng.choice(hero_pool if frac < 0.35 else (frost_list if frac < 0.65 else cobble_list))
            tone = _pick_tone(gz, max(0.0, gz * 2.0), rng)
            xf = _make_rock_transform(wx, wy, gz, 0.0, mnx, mny, catalog[mp], target_xy, rng.uniform(0.46, 0.80), 0.42, rng, tilt_deg=16.0)
            push(mp, tone, frac < 0.45, 0 if frac < 0.55 else 24000, xf)
            counts_by_layer["mouth_hero_boulders"] += 1

        # 3. Dramatic large partly-submerged boulders stepping out into the mouth water!
        for k in range(11):
            frac_in = k / 10.0
            fwd = rng.uniform(-350.0, 1850.0)
            lat = side * rng.uniform(m_hw * 0.25, m_hw * 0.96)
            wx = mx + mtx * fwd + mnx * lat
            wy = my + mty * fwd + mny * lat
            gz = trace_landscape_z(wx, wy, 0.0)
            target_xy = rng.uniform(240.0, 440.0) * (1.0 - 0.30 * frac_in)
            mp = rng.choice(hero_pool)
            xf = _make_rock_transform(wx, wy, gz, 0.0, mnx, mny, catalog[mp], target_xy, rng.uniform(0.62, 0.88), 0.34, rng, tilt_deg=11.0)
            push(mp, "slate" if rng.random() < 0.55 else "wet", True, 0, xf)
            counts_by_layer["mouth_hero_boulders"] += 1

    # -------------------------------------------------------------------------
    # SPAWN SINGLE CLEAN ACTOR WITH ORGANIZED NANITE ISM COMPONENTS
    # -------------------------------------------------------------------------
    armor_actor = eas.spawn_actor_from_class(unreal.Actor, unreal.Vector(0.0, 0.0, 0.0))
    armor_actor.set_actor_label(ACTOR_LABEL)

    sds = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    handles = sds.k2_gather_subobject_data_for_instance(armor_actor)
    root_handle = handles[0]

    # Ensure actor has a static SceneComponent root
    root_params = unreal.AddNewSubobjectParams()
    root_params.set_editor_property("parent_handle", root_handle)
    root_params.set_editor_property("new_class", unreal.SceneComponent)
    scene_root_handle, fail_reason = sds.add_new_subobject(root_params)
    scene_root_data = sds.k2_find_subobject_data_from_handle(scene_root_handle)
    scene_root = unreal.SubobjectDataBlueprintFunctionLibrary.get_object(scene_root_data)
    if scene_root:
        scene_root.set_editor_property("mobility", unreal.ComponentMobility.STATIC)

    mat_cache: Dict[str, unreal.MaterialInterface] = {}
    total_instances = 0
    comp_count = 0

    for (mesh_path, mat_path, has_collision, cull_dist), transforms in buckets.items():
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
        ism_data = sds.k2_find_subobject_data_from_handle(ism_handle)
        ism = unreal.SubobjectDataBlueprintFunctionLibrary.get_object(ism_data)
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
        if has_collision:
            ism.set_collision_profile_name("BlockAll")
        else:
            ism.set_collision_profile_name("NoCollision")
            ism.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)

        # Batch add all transforms in a single C++ call
        ism.add_instances(transforms, False, True, False)
        total_instances += len(transforms)
        comp_count += 1
        if comp_count % 10 == 0:
            await asyncio.sleep(0)

    armor_actor.modify()
    return {
        "actor": ACTOR_LABEL,
        "ism_components": comp_count,
        "total_instances": total_instances,
        "counts_by_layer": counts_by_layer,
        "corridor_samples": len(samples),
    }
