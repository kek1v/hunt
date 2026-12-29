"""Sculpt rocky valley hills, natural depressions/hollows, and dramatic rocky river gorges
on L_BigHole_32km, paired with photorealistic Fab Quixel Megascans Nanite cliffs and talus.

Layers additively on top of `Saved/Montana/Valley/Rivers/` (`merged.r16`, `uplift.r16`,
`field.bin`, `T_BigHoleWaterZ.png`) while strictly preserving (dz == 0):
- Every wet river cell and immediate 16 m shoreline (all 64 SM_BigHole_* meshes, BigHole_Current,
  T_BigHoleWaterZ, T_BigHoleRiverbed, and RiverDetail_* remain 100% intact).
- Confluence C++ automation test vertex `(2809, 1550)` + 90 m safety buffer.
- Vistas overlooks, spring pond, cascade chutes (`3150..3995, -1200..-750`).
- Player Start `(3763.78, 566.93)` + 85 m safety buffer.
- Existing Highlands `Outcrop_*` rock cluster footprints + outer 2200 m mountain rim.
"""
from __future__ import annotations

import json
import math
from pathlib import Path
from typing import Dict, List, Tuple

import numpy as np
from PIL import Image
from scipy import ndimage as ndi

from forest import HALF, N, ROOT, STEP, clip
from highlands import DZ
from river_field import RECORD
from rivers import CONFLUENCE_VERTEX, PLAYER_START_M, WATER_Z_MIN_M, WATER_Z_RANGE_M, _SpatialPoisson
from terrain import sha
from valley import preview, ramp, reachable

RIVERS = ROOT / "Rivers"
OUT = ROOT / "Canyons"
SEED = 20260429

# Exact bounding boxes measured from imported UE 5.9 Nanite StaticMeshes (in metres):
# (width_x_m, depth_y_m, height_z_m, min_z_m, min_y_m, max_y_m, open_back, embed_y_m)
CLIFF_SPECS: Dict[str, Tuple[float, float, float, float, float, float, bool, float]] = {
    "Fab_TundraFormation": (77.13, 28.54, 12.33, -0.09, -14.98, 13.56, True, 2.20),
    "Fab_GraniteCliff":    (29.49,  8.04, 16.27, -1.98,  -4.96,  3.08, True, 0.70),
    "Fab_SharpCliff":      (18.85,  4.59, 10.99,  0.10,  -2.41,  2.18, True, 0.50),
    "Fab_QuarryCliff":     ( 8.76,  2.92,  4.34, -0.14,  -0.03,  2.89, True, 0.95),
    "RockV7_Moss":         ( 6.39,  2.44,  6.12, -3.06,  -1.22,  1.22, False, 0.30),
}

TALUS_SPECS: Dict[str, Tuple[float, float, float, float]] = {
    # (xy_size_m, height_z_m, min_z_m, min_spacing_m)
    "Fab_MossyBoulder":  (1.98, 1.29, -0.06, 4.5),
    "Fab_LichenBoulder": (0.83, 0.46, -0.07, 2.2),
    "TalusRock_E":       (1.50, 0.87, -0.50, 3.5),
    "TalusSimple_05":    (3.92, 3.76, -1.88, 6.0),
    "TalusSimple_08":    (3.40, 3.46, -1.68, 5.5),
    "TalusSimple_10":    (4.31, 2.98, -1.25, 6.5),
}


def _fbm(rng: np.random.Generator, spec: List[Tuple[float, float]]) -> np.ndarray:
    """Prime-ratio non-periodic smooth noise field on (N, N)."""
    acc = np.zeros((N, N), dtype=np.float32)
    for wl_m, weight in spec:
        k = max(6, round(32000.0 / wl_m))
        acc += ndi.zoom(rng.standard_normal((k, k), dtype=np.float32), N / k, order=3) * np.float32(weight)
    return acc


def _warped_ridged(rng: np.random.Generator, xm: np.ndarray, ym: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Generate curved, non-periodic ridged multi-fractal hills + asymmetric scarp orientation."""
    wx = _fbm(rng, [(1187.0, 175.0), (433.0, 62.0), (167.0, 22.0)])
    wy = _fbm(rng, [(1093.0, 175.0), (397.0, 62.0), (151.0, 22.0)])

    # Map warped coordinates back into grid space for organic folded ridges
    u = np.clip((xm + wx) / STEP + HALF, 0.0, N - 1.001)
    v = np.clip((ym + wy) / STEP + HALF, 0.0, N - 1.001)
    coords = np.array([v, u], dtype=np.float32)

    raw_a = _fbm(rng, [(677.0, 0.56), (313.0, 0.30), (139.0, 0.14)])
    raw_b = _fbm(rng, [(487.0, 0.52), (229.0, 0.33), (97.0, 0.15)])
    warped_a = ndi.map_coordinates(raw_a, coords, order=1, mode="nearest")
    warped_b = ndi.map_coordinates(raw_b, coords, order=1, mode="nearest")

    # Ridged folds: sharp rocky crests with natural asymmetric shoulders
    ridge_a = 1.0 - np.abs(np.tanh(warped_a * 1.15))
    ridge_b = 1.0 - np.abs(np.tanh(warped_b * 1.05))
    ridge = (0.64 * (ridge_a ** 1.45) + 0.36 * (ridge_b ** 1.35)).astype(np.float32)

    # Secondary asymmetric scarp factor (steeper on one side of each fold, gentler ramp on the other)
    scarp = ramp((warped_a + 0.38 * warped_b + 0.18) * 1.85).astype(np.float32)
    macro_sel = _fbm(rng, [(1613.0, 0.58), (691.0, 0.30), (269.0, 0.12)])
    return ridge, scarp, macro_sel


def build_hard_protection(
    out_dist: np.ndarray,
    relief: dict,
    vistas_meta: dict | None,
) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Build smooth protection weights (0.0 inside protected zones, 1.0 outside).

    Returns:
      protect_general: 0 on out_dist<=16m, Confluence, PlayerStart, Vistas, Rim, Outcrops.
      protect_non_river: same EXCEPT does not include out_dist (so gorges can use custom 16.5m ramp).
      no_cliff_mask: boolean mask where no new cliff/talus should be placed.
    """
    y_idx, x_idx = np.ogrid[:N, :N]
    xm = (x_idx - HALF) * STEP
    ym = (y_idx - HALF) * STEP

    # 1. Outer mountain rim (keep watershed perimeter untouched!)
    edge_m = 16000.0 - np.maximum(np.abs(xm), np.abs(ym))
    w_rim = ramp((edge_m - 2200.0) / 1400.0)

    # 2. Confluence C++ test vertex (6118.11, -3795.28)
    ci, cj = CONFLUENCE_VERTEX
    cx_m = (ci - HALF) * STEP
    cy_m = (cj - HALF) * STEP
    d_conf = np.hypot(xm - cx_m, ym - cy_m)
    w_conf = ramp((d_conf - 90.0) / 95.0)

    # 3. Player Start (3763.78, 566.93)
    d_start = np.hypot(xm - PLAYER_START_M[0], ym - PLAYER_START_M[1])
    w_start = ramp((d_start - 85.0) / 95.0)

    # 4. Vistas / Spring / Cascade / Overlooks box (3150..3995, -1200..-750)
    dx_v = np.maximum(0.0, np.maximum(3150.0 - xm, xm - 3995.0))
    dy_v = np.maximum(0.0, np.maximum(-1200.0 - ym, ym + 750.0))
    d_vistas = np.hypot(dx_v, dy_v)
    w_vistas = ramp((d_vistas - 24.0) / 95.0)

    # 5. Existing Highlands Outcrop_* & Vistas spring rocks (prevent floating/burying existing rocks!)
    outcrop_pts = np.zeros((N, N), dtype=bool)
    for groups in relief["blocks"].values():
        for kind, rows in groups.items():
            for row in rows:
                ii = max(0, min(N - 1, round(row[0] / 100.0 / STEP) + HALF))
                jj = max(0, min(N - 1, round(row[1] / 100.0 / STEP) + HALF))
                outcrop_pts[jj, ii] = True
    if vistas_meta and "rocks" in vistas_meta:
        for rows in vistas_meta["rocks"].values():
            for row in rows:
                ii = max(0, min(N - 1, round(row[0] / 100.0 / STEP) + HALF))
                jj = max(0, min(N - 1, round(row[1] / 100.0 / STEP) + HALF))
                outcrop_pts[jj, ii] = True
    d_outcrop = ndi.distance_transform_edt(~outcrop_pts).astype(np.float32) * STEP
    w_outcrop = ramp((d_outcrop - 26.0) / 54.0)

    protect_non_river = (w_rim * w_conf * w_start * w_vistas * w_outcrop).astype(np.float32)
    w_river = ramp((out_dist - 16.0) / 22.0)
    protect_general = (protect_non_river * w_river).astype(np.float32)

    no_cliff_mask = (
        (d_conf < 85.0)
        | (d_start < 75.0)
        | (d_vistas < 35.0)
        | (d_outcrop < 22.0)
        | (edge_m < 2100.0)
    )
    return protect_general, protect_non_river, no_cliff_mask


def sculpt_canyon_terrain(
    z: np.ndarray,
    wet: np.ndarray,
    out_dist: np.ndarray,
    water_z_m: np.ndarray,
    protect_general: np.ndarray,
    protect_non_river: np.ndarray,
    rng: np.random.Generator,
) -> Dict[str, np.ndarray]:
    """Compute additive terrain delta (metres) with 3 sculpted Montana valley landforms:
    1. Rocky hills & asymmetric cliff escarpments across empty flat valley plains (+16..+64 m).
    2. Natural glacial depressions / hollows / sunken dry draws (-5..-18 m).
    3. Dramatic rocky river gorges rising sharply outside out_dist > 16.5 m (+18..+52 m).
    """
    y_idx, x_idx = np.ogrid[:N, :N]
    xm = (x_idx - HALF) * STEP
    ym = (y_idx - HALF) * STEP

    gy, gx = np.gradient(z, STEP)
    slope = np.hypot(gx, gy).astype(np.float32)
    smooth_slope = ndi.gaussian_filter(slope, sigma=4.0)

    # Flat/gentle valley expanses (targets the 68 km2 of bare empty plains without distorting tall mountains!)
    plain_mask = (ramp((0.155 - smooth_slope) / 0.085) * ramp((1030.0 - z) / 145.0)).astype(np.float32)

    ridge, scarp, macro_sel = _warped_ridged(rng, xm, ym)
    detail_crag = _fbm(rng, [(127.0, 0.55), (53.0, 0.30), (23.0, 0.15)])
    gorge_macro = _fbm(rng, [(1543.0, 0.58), (647.0, 0.30), (251.0, 0.12)])
    hollow_field = _fbm(rng, [(461.0, 0.54), (199.0, 0.34), (79.0, 0.12)])

    # --- 1. Rocky Valley Hills & Asymmetric Escarpments (+16..+62 m) ---
    # Leave ~20% natural winding valley openings & sightlines while breaking up ALL huge >400m flat plains!
    hill_selector = ramp((macro_sel + 0.52) / 0.92)
    # Gently highlight the flat plain inside the user's showcase view corridor (x: 2900..5350, y: -5600..-3950)
    # using smooth radial envelopes so transitions stay 100% organic!
    d_view_hill1 = np.hypot((xm - 4520.0) / 520.0, (ym + 4620.0) / 360.0)
    d_view_hill2 = np.hypot((xm - 3560.0) / 580.0, (ym + 5280.0) / 420.0)
    view_hill_boost = (
        0.82 * ramp(1.15 - d_view_hill1)
        + 0.78 * ramp(1.15 - d_view_hill2)
    ).astype(np.float32)

    hill_env = np.clip(hill_selector * 0.85 + view_hill_boost * 0.65, 0.0, 1.15)
    # Asymmetric cuesta silhouette: gentle climb + steep cliff face!
    hill_shape = (0.58 * ridge + 0.42 * (ridge * scarp)) * (0.86 + 0.24 * np.tanh(detail_crag))
    hills_dz = (
        (18.0 + 44.0 * hill_shape)
        * ramp((ridge - 0.14) / 0.52)
        * hill_env
        * plain_mask
        * ramp((out_dist - 22.0) / 42.0)
        * protect_general
    ).astype(np.float32)

    # --- 2. Natural Depressions / Kettle Hollows / Sheltered Draws (-5..-18 m) ---
    # Carve negative relief in dry plains away from active river water (out_dist > 50m) where hills are low!
    d_view_hollow = np.hypot((xm - 4860.0) / 260.0, (ym + 4140.0) / 210.0)
    d_view_hollow2 = np.hypot((xm - 3980.0) / 290.0, (ym + 5040.0) / 230.0)
    view_hollow_boost = (
        0.88 * ramp(1.05 - d_view_hollow)
        + 0.80 * ramp(1.05 - d_view_hollow2)
    ).astype(np.float32)

    hollow_raw = np.maximum(
        ramp((-hollow_field - 0.48) / 0.82),
        view_hollow_boost * (0.72 + 0.28 * np.clip(0.5 - detail_crag * 0.4, 0.0, 1.0)),
    )
    # Keep hollows off steep hill crests so depressions nestle naturally between hills!
    low_hill_gate = ramp((10.0 - hills_dz) / 10.0)
    dry_basin_gate = ramp((out_dist - 48.0) / 36.0) * ramp((z - 814.0) / 12.0)
    hollow_depth = (
        (6.0 + 13.0 * hollow_raw)
        * hollow_raw
        * plain_mask
        * low_hill_gate
        * dry_basin_gate
        * protect_general
    ).astype(np.float32)
    # Clamp hollow floors safely above regional minimum elevation (798 m)
    max_safe_cut = np.maximum(0.0, z - np.maximum(798.0, water_z_m - 12.0))
    hollows_dz = -np.minimum(hollow_depth, max_safe_cut).astype(np.float32)

    # --- 3. Rocky River Gorges / Canyons (+20..+52 m bluffs rising right beside rivers!) ---
    # Select ~34% of valley river reaches organically + highlight the river cutting through the showcase plain!
    d_view_gorge = np.hypot((xm - 4180.0) / 960.0, (ym + 4680.0) / 680.0)
    gorge_reach = np.clip(
        ramp((gorge_macro - 0.20) / 0.72) + 0.92 * ramp(1.15 - d_view_gorge),
        0.0,
        1.0,
    ).astype(np.float32)

    # Sharp canyon bluff profile: strictly ZERO for out_dist <= 16.0m (water & banks untouched!),
    # climbing steeply across 16.5..78m right beside the river, rolling back into forested rims over 85..270m!
    bluff_rise = ramp((out_dist - 16.2) / 56.0) ** 0.78
    bluff_back = ramp((265.0 - out_dist) / 175.0)
    buttress = 0.78 + 0.34 * np.clip(0.5 + 0.65 * detail_crag, 0.0, 1.0)
    # Focus gorges in valley/foothill rivers (z < 1120 m) where rivers previously ran through flat plains
    valley_river_gate = ramp((1120.0 - z) / 160.0) * ramp((0.28 - smooth_slope) / 0.14)
    gorge_dz = (
        (22.0 + 30.0 * gorge_reach * buttress)
        * bluff_rise
        * bluff_back
        * gorge_reach
        * valley_river_gate
        * protect_non_river
    ).astype(np.float32)

    # Combine smoothly: positive hills/gorges use smooth-max so overlapping gorge + hill never create spikes,
    # then add negative hollows!
    pos_dz = np.maximum(hills_dz, gorge_dz) + 0.25 * np.minimum(hills_dz, gorge_dz)
    raw_dz = pos_dz + hollows_dz

    # Light geological smoothing (sigma=1.15 -> ~9m) keeps cliff scarps sharp while removing grid stairsteps
    dz_smooth = ndi.gaussian_filter(raw_dz, sigma=1.15).astype(np.float32)

    # Re-enforce HARD zero-displacement on wet cells + 16m river buffer + protected landmarks!
    hard_river = ramp((out_dist - 16.0) / 8.0)
    dz_final = (dz_smooth * hard_river * protect_non_river).astype(np.float32)
    dz_final[out_dist <= 16.0] = 0.0
    dz_final[wet] = 0.0
    dz_final[protect_non_river <= 1e-4] = 0.0

    # Classify landform zones for targeted Fab cliff & talus placement!
    gorge_wall_score = (
        ramp((gorge_dz - 5.0) / 18.0)
        * ramp((out_dist - 14.0) / 12.0)
        * ramp((95.0 - out_dist) / 35.0)
    ).astype(np.float32)
    hollow_rim_score = (
        ramp((-hollows_dz - 2.5) / 6.0)
        * (ndi.maximum_filter((-hollows_dz > 3.5).astype(np.float32), size=7) > 0.5)
    ).astype(np.float32)
    hill_scarp_score = ramp((hills_dz - 8.0) / 22.0).astype(np.float32)

    return dict(
        dz_m=dz_final,
        hills_dz=hills_dz,
        hollows_dz=hollows_dz,
        gorge_dz=gorge_dz,
        gorge_wall_score=gorge_wall_score,
        hollow_rim_score=hollow_rim_score,
        hill_scarp_score=hill_scarp_score,
    )


def place_fab_cliffs_and_talus(
    z: np.ndarray,
    wet: np.ndarray,
    out_dist: np.ndarray,
    sculpt: Dict[str, np.ndarray],
    no_cliff_mask: np.ndarray,
    rng: np.random.Generator,
) -> Tuple[Dict[str, Dict[str, List[List[float]]]], Dict[str, Dict[str, List[List[float]]]], np.ndarray, dict]:
    """Place photorealistic Fab Megascans Nanite cliffs on steep gorge walls, hill escarpments,
    and hollow rims, plus 360-deg closed mossy talus boulders at cliff bases & river gorge banks.

    Every open-back Fab cliff (`Fab_GraniteCliff`, `Fab_SharpCliff`, `Fab_TundraFormation`,
    `Fab_QuarryCliff`) is oriented strictly downhill (`yaw = fall_deg - 90.0` so local `+Y` faces
    downhill), shifted uphill into the slope so its open `-Y` back is 100% buried inside terrain,
    and checked at 5 footprint points so zero corners float and zero backfaces are exposed.
    """
    gy, gx = np.gradient(z, STEP)
    slope = np.hypot(gx, gy).astype(np.float32)
    gorge_wall = sculpt["gorge_wall_score"]
    hill_scarp = sculpt["hill_scarp_score"]
    hollow_rim = sculpt["hollow_rim_score"]

    def ground(xm: float, ym: float) -> float:
        u = xm / STEP + HALF
        v = ym / STEP + HALF
        ix = max(1, min(N - 3, int(u)))
        iy = max(1, min(N - 3, int(v)))
        a, b = u - ix, v - iy
        return float(
            (1.0 - max(a, b)) * z[iy, ix]
            + abs(a - b) * z[iy + (1 if b > a else 0), ix + (1 if a >= b else 0)]
            + min(a, b) * z[iy + 1, ix + 1]
        )

    def dist_at(xm: float, ym: float) -> float:
        ix = max(0, min(N - 1, int(round(xm / STEP + HALF))))
        iy = max(0, min(N - 1, int(round(ym / STEP + HALF))))
        return float(out_dist[iy, ix])

    def grad_at(xm: float, ym: float) -> Tuple[float, float, float]:
        ix = max(0, min(N - 1, int(round(xm / STEP + HALF))))
        iy = max(0, min(N - 1, int(round(ym / STEP + HALF))))
        gxv, gyv = float(gx[iy, ix]), float(gy[iy, ix])
        return gxv, gyv, math.hypot(gxv, gyv)

    # 4x4 km blocks on MainPartition for monumental cliffs; 2x2 km blocks on Forest grid for talus
    cliffs_4km: Dict[str, Dict[str, List[List[float]]]] = {}
    talus_2km: Dict[str, Dict[str, List[List[float]]]] = {}
    cliff_exclusion = np.zeros((N, N), dtype=bool)
    stats = dict(gorge_cliffs=0, hill_cliffs=0, hollow_cliffs=0, pillar_rocks=0, talus_boulders=0)

    def mark_excl(xm: float, ym: float, radius_m: float) -> None:
        ci = int(round(xm / STEP + HALF))
        cj = int(round(ym / STEP + HALF))
        r = max(1, int(math.ceil(radius_m / STEP)))
        j0, j1 = max(0, cj - r), min(N, cj + r + 1)
        i0, i1 = max(0, ci - r), min(N, ci + r + 1)
        yy, xx = np.ogrid[j0:j1, i0:i1]
        cliff_exclusion[j0:j1, i0:i1] |= ((xx - ci) ** 2 + (yy - cj) ** 2) * (STEP * STEP) <= (radius_m * radius_m)

    def add_cliff(kind: str, xm: float, ym: float, zm: float, yaw: float, pitch: float, roll: float,
                  sx: float, sy: float, sz: float, excl_r_m: float) -> None:
        by = int((ym + 16000.0) // 4000.0)
        bx = int((xm + 16000.0) // 4000.0)
        if not (0 <= bx < 8 and 0 <= by < 8):
            return
        key = f"{by}_{bx}"
        cliffs_4km.setdefault(key, {}).setdefault(kind, []).append([
            round(xm * 100.0, 1), round(ym * 100.0, 1), round(zm * 100.0, 1),
            round(yaw, 1), round(pitch, 1), round(roll, 1),
            round(sx, 3), round(sy, 3), round(sz, 3),
        ])
        mark_excl(xm, ym, excl_r_m)

    def add_talus(kind: str, xm: float, ym: float, zm: float, yaw: float, pitch: float, roll: float,
                  sx: float, sy: float, sz: float, excl_r_m: float = 0.0) -> None:
        tj = int((ym + 16000.0) // 2000.0)
        ti = int((xm + 16000.0) // 2000.0)
        if not (0 <= ti < 16 and 0 <= tj < 16):
            return
        key = f"{tj:02}_{ti:02}"
        talus_2km.setdefault(key, {}).setdefault(kind, []).append([
            round(xm * 100.0, 1), round(ym * 100.0, 1), round(zm * 100.0, 1),
            round(yaw, 1), round(pitch, 1), round(roll, 1),
            round(sx, 3), round(sy, 3), round(sz, 3),
        ])
        if excl_r_m > 0.0:
            mark_excl(xm, ym, excl_r_m)

    cliff_poisson = _SpatialPoisson(10.0)
    talus_poisson = _SpatialPoisson(2.6)

    def try_place_open_fab_cliff(
        kind: str,
        xm: float,
        ym: float,
        sx: float,
        sy: float,
        sz: float,
        min_sep_m: float,
        max_slope_z_margin: float = 0.16,
        spawn_flanks: bool = True,
    ) -> bool:
        """Ground-check, downhill-orient, and uphill-embed an open-back Fab Megascans cliff.

        Positions the sculpted `+Y` face boldly forward of the terrain slope while keeping the open
        `-Y` back buried safely inside the hillside (`embed_y_m`), with cliff tops capped close to
        the slope behind (`max_slope_z_margin = 0.16`) so scan rims look 100% geological.
        """
        wx, dy, hz, min_z, min_y, max_y, is_open, embed_y = CLIFF_SPECS[kind]
        gxv, gyv, sl = grad_at(xm, ym)
        if sl < 0.20:
            return False

        # Downhill direction (dx, dy); local +Y faces downhill when yaw = fall_deg - 90.0
        fall = math.atan2(-gyv, -gxv)
        dfx, dfy = math.cos(fall), math.sin(fall)
        tx, ty = -dfy, dfx  # tangent along contour (local +X)

        # Embed center slightly uphill so open -Y back stays buried inside terrain while +Y face juts boldly out!
        embed_m = embed_y * sy
        cx = xm - dfx * embed_m
        cy = ym - dfy * embed_m

        # Never encroach into active river water!
        front_reach = max(1.0, max_y * sy)
        fx, fy = cx + dfx * front_reach, cy + dfy * front_reach
        if dist_at(fx, fy) < 9.5 or dist_at(cx, cy) < 12.0:
            return False
        if not (-14100.0 < cx < 14100.0 and -14100.0 < cy < 14100.0):
            return False
        ci, cj = int(round(cx / STEP + HALF)), int(round(cy / STEP + HALF))
        if no_cliff_mask[cj, ci]:
            return False

        half_w = 0.44 * wx * sx
        h_front = ground(fx, fy)
        h_left = ground(cx + tx * half_w + dfx * 0.55 * front_reach, cy + ty * half_w + dfy * 0.55 * front_reach)
        h_right = ground(cx - tx * half_w + dfx * 0.55 * front_reach, cy - ty * half_w + dfy * 0.55 * front_reach)
        back_reach = max(2.2, (abs(min_y) + 0.30 * dy) * sy)
        h_back = ground(cx - dfx * back_reach, cy - dfy * back_reach)
        h_back_l = ground(cx - dfx * back_reach + tx * half_w * 0.72, cy - dfy * back_reach + ty * half_w * 0.72)
        h_back_r = ground(cx - dfx * back_reach - tx * half_w * 0.72, cy - dfy * back_reach - ty * half_w * 0.72)

        # Ensure the terrain at the back is actually higher than the front (true hillslope, not crest!)
        min_front = min(h_front, h_left, h_right)
        min_back = min(h_back, h_back_l, h_back_r)
        if min_back < min_front + 2.4:
            return False

        # Anchor bottom firmly below the lowest front corner (ZERO floating edges!)
        burial_m = 1.40 + 0.11 * hz * sz
        zm = min_front - min_z * sz - burial_m
        top_z = zm + (min_z + hz) * sz

        # Strict open-back & top-rim burial: never let a flat scan top poke high above the hillside!
        pitch_deg = float(rng.uniform(-4.0, 3.0))
        if is_open:
            max_top = min_back + max_slope_z_margin * hz * sz
            if top_z > max_top:
                zm -= (top_z - max_top)
                top_z = zm + (min_z + hz) * sz
            # Make sure cliff still exposes at least 4.2 m of dramatic vertical rock face above front!
            if top_z - min_front < 4.2:
                return False

        if not cliff_poisson.try_insert(cx, cy, min_sep_m):
            return False

        yaw_deg = math.degrees(fall) - 90.0 + float(rng.uniform(-8.0, 8.0))
        roll_deg = float(rng.uniform(-3.5, 3.5))
        add_cliff(kind, cx, cy, zm, yaw_deg, pitch_deg, roll_deg, sx, sy, sz, excl_r_m=max(6.5, 0.44 * wx * sx))

        # Flank major gorge/hill cliffs with 1-2 interlocking shoulder ledges & 360-deg mossy shoulder crags
        # so cliffs form continuous geological walls instead of isolated single slabs!
        if spawn_flanks and kind in ("Fab_GraniteCliff", "Fab_SharpCliff", "Fab_TundraFormation"):
            for side in (-1.0, 1.0):
                if rng.random() > 0.68:
                    continue
                step_along = side * (half_w * float(rng.uniform(0.72, 1.08)))
                step_slope = float(rng.uniform(-3.5, 3.5))
                sx_f = xm + tx * step_along + dfx * step_slope
                sy_f = ym + ty * step_along + dfy * step_slope
                if rng.random() < 0.62:
                    fkind = "Fab_QuarryCliff" if rng.random() < 0.55 else "Fab_SharpCliff"
                    fsc = float(rng.uniform(1.10, 1.85)) if fkind == "Fab_QuarryCliff" else float(rng.uniform(0.75, 1.25))
                    try_place_open_fab_cliff(
                        fkind, sx_f, sy_f, fsc, fsc * 1.15, fsc * float(rng.uniform(0.85, 1.20)),
                        min_sep_m=max(7.5, min_sep_m * 0.55), max_slope_z_margin=0.04, spawn_flanks=False,
                    )
                else:
                    try_place_closed_pillar(sx_f, sy_f, scale_mult=float(rng.uniform(0.85, 1.25)), min_sep_m=7.5)

        # Scatter 4-8 tumbled 360-deg mossy boulders at the foot of the cliff!
        n_talus = int(rng.integers(4, 9))
        for _ in range(n_talus):
            along = float(rng.uniform(-half_w * 1.15, half_w * 1.15))
            out_f = front_reach + float(rng.uniform(0.5, 9.0))
            bx = cx + tx * along + dfx * out_f
            by = cy + ty * along + dfy * out_f
            if dist_at(bx, by) < 7.5 or not (-14500.0 < bx < 14500.0 and -14500.0 < by < 14500.0):
                continue
            r_pick = float(rng.random())
            if r_pick < 0.42:
                tk, lo, hi = "Fab_MossyBoulder", 0.95, 2.55
            elif r_pick < 0.72:
                tk, lo, hi = "Fab_LichenBoulder", 1.10, 2.50
            elif r_pick < 0.86:
                tk, lo, hi = "TalusRock_E", 1.10, 2.35
            else:
                tk = rng.choice(["TalusSimple_05", "TalusSimple_08", "TalusSimple_10"])
                lo, hi = 0.52, 1.20
            if not talus_poisson.try_insert(bx, by, TALUS_SPECS[tk][3] * 0.68):
                continue
            bh = ground(bx, by)
            ts = float(rng.uniform(lo, hi))
            tz = bh - TALUS_SPECS[tk][2] * ts - 0.25 * TALUS_SPECS[tk][1] * ts
            add_talus(
                tk, bx, by, tz,
                float(rng.uniform(-180.0, 180.0)),
                float(rng.uniform(-18.0, 18.0)),
                float(rng.uniform(-18.0, 18.0)),
                ts * float(rng.uniform(0.86, 1.16)),
                ts * float(rng.uniform(0.86, 1.16)),
                ts * float(rng.uniform(0.80, 1.18)),
                excl_r_m=max(2.2, 0.55 * TALUS_SPECS[tk][0] * ts) if ts * TALUS_SPECS[tk][0] > 2.6 else 0.0,
            )
            stats["talus_boulders"] += 1
        return True

    def try_place_closed_pillar(xm: float, ym: float, scale_mult: float = 1.0, min_sep_m: float = 11.0) -> bool:
        """Place 360-deg closed mossy crag rock (`RockV7_Moss` or mega `Fab_MossyBoulder`) on crests/rims."""
        if not (-14100.0 < xm < 14100.0 and -14100.0 < ym < 14100.0):
            return False
        if dist_at(xm, ym) < 12.5:
            return False
        ci, cj = int(round(xm / STEP + HALF)), int(round(ym / STEP + HALF))
        if no_cliff_mask[cj, ci]:
            return False
        if not cliff_poisson.try_insert(xm, ym, min_sep_m):
            return False

        h = ground(xm, ym)
        if rng.random() < 0.58:
            kind = "RockV7_Moss"
            sc = float(rng.uniform(1.15, 2.35)) * scale_mult
            zm = h + 0.12 * sc
            add_cliff(
                kind, xm, ym, zm,
                float(rng.uniform(-180.0, 180.0)),
                float(rng.uniform(-16.0, 16.0)),
                float(rng.uniform(-16.0, 16.0)),
                sc * float(rng.uniform(0.85, 1.25)),
                sc * float(rng.uniform(0.85, 1.25)),
                sc * float(rng.uniform(0.75, 1.15)),
                excl_r_m=3.8 * sc,
            )
        else:
            # Giant 360-deg closed Fab Mossy Boulder outcrop (4-8m wide!)
            sc = float(rng.uniform(2.0, 4.1)) * scale_mult
            zm = h - 0.34 * sc
            add_talus(
                "Fab_MossyBoulder", xm, ym, zm,
                float(rng.uniform(-180.0, 180.0)),
                float(rng.uniform(-14.0, 14.0)),
                float(rng.uniform(-14.0, 14.0)),
                sc * float(rng.uniform(0.90, 1.22)),
                sc * float(rng.uniform(0.90, 1.22)),
                sc * float(rng.uniform(0.78, 1.15)),
                excl_r_m=1.15 * sc,
            )
        stats["pillar_rocks"] += 1
        return True

    # === PASS 1: Continuous Interlocking River Gorge Cliff Walls (rivers flowing straight between Fab cliffs!) ===
    gorge_cand = (gorge_wall > 0.20) & (slope > 0.21) & (~no_cliff_mask) & (out_dist >= 14.5) & (out_dist <= 92.0)
    g_score = np.where(gorge_cand, slope * (0.65 + 0.55 * gorge_wall) * rng.uniform(0.75, 1.25, z.shape).astype(np.float32), 0.0)
    gj, gi = np.nonzero((g_score > 0.20) & (g_score == ndi.maximum_filter(g_score, size=3)))
    order = rng.permutation(len(gi))
    for idx in order:
        xm = float((gi[idx] - HALF) * STEP + rng.uniform(-3.0, 3.0))
        ym = float((gj[idx] - HALF) * STEP + rng.uniform(-3.0, 3.0))
        r = float(rng.random())
        if r < 0.34:
            sc = float(rng.uniform(0.88, 1.42))
            ok = try_place_open_fab_cliff("Fab_GraniteCliff", xm, ym, sc, sc * float(rng.uniform(0.95, 1.25)), sc * float(rng.uniform(0.85, 1.18)), 15.0)
        elif r < 0.65:
            sc = float(rng.uniform(0.92, 1.52))
            ok = try_place_open_fab_cliff("Fab_SharpCliff", xm, ym, sc, sc * float(rng.uniform(0.95, 1.25)), sc * float(rng.uniform(0.88, 1.22)), 13.0)
        elif r < 0.82:
            sc = float(rng.uniform(0.60, 0.98))
            ok = try_place_open_fab_cliff("Fab_TundraFormation", xm, ym, sc, sc * float(rng.uniform(0.85, 1.05)), sc * float(rng.uniform(0.92, 1.30)), 28.0)
        else:
            sc = float(rng.uniform(1.30, 2.20))
            ok = try_place_open_fab_cliff("Fab_QuarryCliff", xm, ym, sc, sc * float(rng.uniform(1.0, 1.35)), sc * float(rng.uniform(1.0, 1.40)), 10.5)
        if ok:
            stats["gorge_cliffs"] += 1
        elif rng.random() < 0.65:
            try_place_closed_pillar(xm, ym, scale_mult=1.12, min_sep_m=10.5)

    # === PASS 2: Rocky Valley Hill Escarpments & Crag Crowns (replacing flat empty plains!) ===
    hill_cand = (hill_scarp > 0.20) & (slope > 0.21) & (~no_cliff_mask) & (out_dist > 26.0)
    h_score = np.where(hill_cand, slope * (0.55 + 0.65 * hill_scarp) * rng.uniform(0.70, 1.30, z.shape).astype(np.float32), 0.0)
    hj, hi = np.nonzero((h_score > 0.19) & (h_score == ndi.maximum_filter(h_score, size=6)))
    order = rng.permutation(len(hi))
    for idx in order:
        xm = float((hi[idx] - HALF) * STEP + rng.uniform(-4.0, 4.0))
        ym = float((hj[idx] - HALF) * STEP + rng.uniform(-4.0, 4.0))
        r = float(rng.random())
        if r < 0.30:
            sc = float(rng.uniform(0.82, 1.36))
            ok = try_place_open_fab_cliff("Fab_GraniteCliff", xm, ym, sc, sc, sc * float(rng.uniform(0.82, 1.16)), 17.0)
        elif r < 0.58:
            sc = float(rng.uniform(0.88, 1.46))
            ok = try_place_open_fab_cliff("Fab_SharpCliff", xm, ym, sc, sc, sc * float(rng.uniform(0.85, 1.20)), 14.5)
        elif r < 0.78:
            sc = float(rng.uniform(0.58, 0.94))
            ok = try_place_open_fab_cliff("Fab_TundraFormation", xm, ym, sc, sc * 0.92, sc * float(rng.uniform(0.95, 1.30)), 32.0)
        else:
            sc = float(rng.uniform(1.20, 2.15))
            ok = try_place_open_fab_cliff("Fab_QuarryCliff", xm, ym, sc, sc * 1.15, sc * float(rng.uniform(1.0, 1.35)), 11.5)
        if ok:
            stats["hill_cliffs"] += 1
        elif rng.random() < 0.55:
            try_place_closed_pillar(xm, ym, scale_mult=1.02, min_sep_m=12.0)

    # === PASS 3: Sunken Hollow / Kettle Depression Rim Ledges & Mossy Boulders ===
    hol_cand = (hollow_rim > 0.22) & (slope > 0.16) & (~no_cliff_mask) & (out_dist > 45.0)
    k_score = np.where(hol_cand, slope * rng.uniform(0.70, 1.30, z.shape).astype(np.float32), 0.0)
    kj, ki = np.nonzero((k_score > 0.16) & (k_score == ndi.maximum_filter(k_score, size=9)))
    for idx in rng.permutation(len(ki)):
        xm = float((ki[idx] - HALF) * STEP + rng.uniform(-3.0, 3.0))
        ym = float((kj[idx] - HALF) * STEP + rng.uniform(-3.0, 3.0))
        if slope[kj[idx], ki[idx]] > 0.24 and rng.random() < 0.55:
            sc = float(rng.uniform(1.05, 1.80))
            if try_place_open_fab_cliff("Fab_QuarryCliff", xm, ym, sc, sc * 1.1, sc * 1.15, 14.0):
                stats["hollow_cliffs"] += 1
                continue
        if try_place_closed_pillar(xm, ym, scale_mult=0.85, min_sep_m=14.0):
            stats["hollow_cliffs"] += 1

    # === PASS 4: Gorge Shoreline Tumbled Mossy Boulders right beside cliffs & river edge ===
    shore_cand = (sculpt["gorge_dz"] > 0.1) & (out_dist >= 11.0) & (out_dist <= 30.0) & (~no_cliff_mask)
    sj, si = np.nonzero(shore_cand)
    if len(si):
        pick = rng.choice(len(si), size=min(len(si), 3600), replace=False)
        for idx in pick:
            xm = float((si[idx] - HALF) * STEP + rng.uniform(-3.5, 3.5))
            ym = float((sj[idx] - HALF) * STEP + rng.uniform(-3.5, 3.5))
            if dist_at(xm, ym) < 10.0:
                continue
            r = float(rng.random())
            if r < 0.44:
                tk, lo, hi = "Fab_MossyBoulder", 0.85, 2.25
            elif r < 0.78:
                tk, lo, hi = "Fab_LichenBoulder", 1.10, 2.35
            else:
                tk, lo, hi = "TalusRock_E", 0.95, 2.15
            if not talus_poisson.try_insert(xm, ym, TALUS_SPECS[tk][3] * 1.15):
                continue
            bh = ground(xm, ym)
            ts = float(rng.uniform(lo, hi))
            tz = bh - TALUS_SPECS[tk][2] * ts - 0.22 * TALUS_SPECS[tk][1] * ts
            add_talus(
                tk, xm, ym, tz,
                float(rng.uniform(-180.0, 180.0)),
                float(rng.uniform(-16.0, 16.0)),
                float(rng.uniform(-16.0, 16.0)),
                ts * float(rng.uniform(0.85, 1.18)),
                ts * float(rng.uniform(0.85, 1.18)),
                ts * float(rng.uniform(0.75, 1.15)),
                excl_r_m=max(1.8, 0.5 * TALUS_SPECS[tk][0] * ts) if ts * TALUS_SPECS[tk][0] > 2.4 else 0.0,
            )
            stats["talus_boulders"] += 1

    return cliffs_4km, talus_2km, cliff_exclusion, stats


def build() -> dict:
    OUT.mkdir(parents=True, exist_ok=True)
    base_merged_path = RIVERS / "merged.r16"
    base_uplift_path = RIVERS / "uplift.r16"
    field_path = RIVERS / "field.bin"
    water_z_path = RIVERS / "T_BigHoleWaterZ.png"
    relief_path = ROOT / "Highlands/relief.json"
    vistas_path = ROOT / "Vistas/vistas.json"

    raw_merged = np.fromfile(base_merged_path, "<u2").reshape(N, N).astype(np.int32)
    raw_uplift = np.fromfile(base_uplift_path, "<u2").reshape(N, N).astype(np.int32) - 32768
    z_before = raw_merged.astype(np.float32) * DZ

    water_records = np.fromfile(field_path, RECORD)
    wet = np.zeros((N, N), dtype=bool)
    wet.flat[water_records["key"]] = water_records["depth"] >= 0
    out_dist = ndi.distance_transform_edt(~wet).astype(np.float32) * STEP

    wz_u16 = np.array(Image.open(water_z_path), dtype=np.float32)[:N, :N]
    water_z_m = WATER_Z_MIN_M + (wz_u16 / 65535.0) * WATER_Z_RANGE_M

    relief = json.loads(relief_path.read_text())
    vistas_meta = json.loads(vistas_path.read_text()) if vistas_path.exists() else None

    protect_general, protect_non_river, no_cliff_mask = build_hard_protection(out_dist, relief, vistas_meta)
    rng = np.random.default_rng(SEED)
    sculpt = sculpt_canyon_terrain(z_before, wet, out_dist, water_z_m, protect_general, protect_non_river, rng)

    # Strictly quantize to Landscape DZ (0.046875 m) and verify zero channel/overflow corruption!
    dz_q = np.rint(sculpt["dz_m"] / DZ).astype(np.int32)
    dz_q[out_dist <= 16.0] = 0
    dz_q[wet] = 0
    dz_q[protect_non_river <= 1e-4] = 0

    new_merged = raw_merged + dz_q
    new_uplift = raw_uplift + dz_q
    if new_merged.min() < 0 or new_merged.max() > 65535:
        raise ValueError(f"Height overflow: [{new_merged.min()}, {new_merged.max()}]")
    if new_uplift.min() < -32767 or new_uplift.max() > 32767:
        raise ValueError(f"Uplift overflow: [{new_uplift.min()}, {new_uplift.max()}]")
    if dz_q[wet].any() or dz_q[out_dist <= 16.0].any():
        raise ValueError("River channel/shoreline was displaced!")

    z_after = new_merged.astype(np.float32) * DZ
    inside = reachable(z_after, STEP)

    # Place photorealistic Fab cliffs & talus on the newly sculpted relief!
    cliffs_4km, talus_2km, cliff_exclusion, place_stats = place_fab_cliffs_and_talus(
        z_after, wet, out_dist, sculpt, no_cliff_mask, np.random.default_rng(SEED + 73)
    )

    # Save binary heightmaps, exclusion mask, preview, and placement manifest
    uplift_path = OUT / "uplift.r16"
    merged_path = OUT / "merged.r16"
    excl_path = OUT / "cliff_mask.npy"
    data_path = OUT / "canyons_data.json"
    manifest_path = OUT / "canyons.json"

    (new_uplift + 32768).astype("<u2").tofile(uplift_path)
    new_merged.astype("<u2").tofile(merged_path)
    np.save(excl_path, cliff_exclusion)

    depths = np.zeros_like(z_after)
    depths.flat[water_records["key"]] = water_records["depth"] * 0.01
    preview(z_after + 1024.0, depths, STEP, OUT)

    # Compute before/after flat plain & relief diagnostics
    y_idx, x_idx = np.ogrid[:N, :N]
    xm = (x_idx - HALF) * STEP
    ym = (y_idx - HALF) * STEP
    inner = (np.abs(xm) < 12000.0) & (np.abs(ym) < 12000.0) & (out_dist > 35.0) & (z_before < 960.0)
    sl_before = np.hypot(*np.gradient(z_before, STEP))
    sl_after = np.hypot(*np.gradient(z_after, STEP))
    flat_before_km2 = float(((sl_before < 0.06) & inner).sum()) * (STEP * STEP) / 1e6
    flat_after_km2 = float(((sl_after < 0.06) & inner).sum()) * (STEP * STEP) / 1e6

    # View cone check at user's exact camera (5493.8, -3981.0, yaw=-147.2)
    th = math.radians(-147.2)
    fwd = (xm - 5493.8) * math.cos(th) + (ym + 3981.0) * math.sin(th)
    lat = -(xm - 5493.8) * math.sin(th) + (ym + 3981.0) * math.cos(th)
    in_view = (fwd > 120.0) & (fwd < 3200.0) & (np.abs(lat) < fwd * 0.95)
    dz_real = dz_q.astype(np.float32) * DZ

    # Count cliffs inside user's view cone
    view_cliffs = 0
    for groups in cliffs_4km.values():
        for rows in groups.values():
            for r in rows:
                px, py = r[0] * 0.01, r[1] * 0.01
                fv = (px - 5493.8) * math.cos(th) + (py + 3981.0) * math.sin(th)
                lv = -(px - 5493.8) * math.sin(th) + (py + 3981.0) * math.cos(th)
                if 120.0 < fv < 3200.0 and abs(lv) < fv * 0.95:
                    view_cliffs += 1

    cliff_counts: Dict[str, int] = {}
    for groups in cliffs_4km.values():
        for k, rows in groups.items():
            cliff_counts[k] = cliff_counts.get(k, 0) + len(rows)
    talus_counts: Dict[str, int] = {}
    for groups in talus_2km.values():
        for k, rows in groups.items():
            talus_counts[k] = talus_counts.get(k, 0) + len(rows)

    data_path.write_text(json.dumps(dict(cliffs_4km=cliffs_4km, talus_2km=talus_2km)))

    manifest = dict(
        seed=SEED,
        base_merged_hash=sha(base_merged_path),
        base_uplift_hash=sha(base_uplift_path),
        field_hash=sha(field_path),
        uplift_hash=sha(uplift_path),
        merged_hash=sha(merged_path),
        data_hash=sha(data_path),
        sculpted_vertices=int((dz_q != 0).sum()),
        raised_vertices=int((dz_q > 0).sum()),
        carved_hollow_vertices=int((dz_q < 0).sum()),
        max_raise_m=round(float(dz_real.max()), 2),
        max_hollow_cut_m=round(float(-dz_real.min()), 2),
        flat_plain_before_km2=round(flat_before_km2, 2),
        flat_plain_after_km2=round(flat_after_km2, 2),
        view_cone_flat_before=round(float((sl_before[in_view] < 0.06).mean()), 3),
        view_cone_flat_after=round(float((sl_after[in_view] < 0.06).mean()), 3),
        view_cone_max_raise_m=round(float(dz_real[in_view].max()), 2),
        view_cone_max_hollow_m=round(float(-dz_real[in_view].min()), 2),
        view_cone_cliffs=view_cliffs,
        reachable_km2=round(float(inside.mean() * 1024.0), 1),
        cliff_blocks=len(cliffs_4km),
        talus_blocks=len(talus_2km),
        cliff_counts=cliff_counts,
        talus_counts=talus_counts,
        total_cliffs=int(sum(cliff_counts.values())),
        total_talus=int(sum(talus_counts.values())),
        placement_breakdown=place_stats,
        cliff_exclusion_frac=round(float(cliff_exclusion.mean()), 4),
    )
    manifest_path.write_text(json.dumps(manifest, indent=2))
    print(json.dumps(manifest, indent=2), flush=True)
    return manifest


if __name__ == "__main__":
    build()
