"""River geomorphology, deepened channels, synchronized flow field, 16-bit smooth
water-surface elevation atlas (`T_BigHoleWaterZ`), riverbed/silt/water atlases,
and continuous non-repeating Poisson-filtered riverbed/bank detail generator
for Big Hole Valley (`L_BigHole_32km`).

Built strictly on top of the post-Vistas state (`Saved/Montana/Valley/Vistas/*`)
without altering the overlooks, spring pond, cascade chutes, or Confluence test vertex.
"""
from __future__ import annotations

import argparse
import json
import math
import struct
import zlib
from pathlib import Path
from typing import Dict, List, Tuple

import numpy as np
from PIL import Image
from scipy import ndimage as ndi
from scipy.spatial import cKDTree

from forest import HALF, N, ROOT, STEP, clip
from highlands import DZ
from river_field import RECORD
from terrain import layout, sha
from valley import CFG, ramp

VISTAS = ROOT / "Vistas"
OUT = ROOT / "Rivers"

# Exact Confluence automation test vertex: (611811.023622, -379527.559055) -> (2809, 1550)
CONFLUENCE_VERTEX = (2809, 1550)
CONFLUENCE_PROTECT_CELLS = 5

# Player start position (metres)
PLAYER_START_M = (3763.78, 566.93)

# Vistas / overlooks / spring / cascade physical protection bounds (metres)
VISTAS_PROTECT_BOX_M = (3180.0, 3965.0, -1170.0, -780.0)

# WaterZ 16-bit encoding range (metres): covers full Big Hole [796..2021m] at 1.95 cm precision
WATER_Z_MIN_M = 780.0
WATER_Z_RANGE_M = 1280.0

# Showcase regions (metres: x0, x1, y0, y1) for optional local boost or --showcase testing
SHOWCASE_BOXES_M = (
    (3600.0, 5400.0, -1150.0, 900.0),    # Main river meander, backwater, riffle, lower cascade creek, diagonal creeks
    (5750.0, 6450.0, -4150.0, -3450.0),  # Big Lake Creek & Big Hole River confluence
)

# 21 distinct Nanite stone/cobble/boulder meshes + wood + riparian plants verified in UE 5.9 Content
# (xy_size_cm, min_z_cm, height_z_cm)
MESH_SPECS: Dict[str, Tuple[float, float, float]] = {
    # 11 Nanite cobbles & medium river stones (11-36 cm)
    "Cobble_01": (12.8, 0.1, 6.3),
    "Cobble_05": (23.6, 0.1, 6.1),
    "Cobble_06": (24.4, 0.2, 13.2),
    "Cobble_07": (25.5, 0.3, 16.2),
    "Cobble_08": (18.2, 0.2, 9.4),
    "Cobble_10": (16.6, 0.1, 6.3),
    "Cobble_12": (13.2, 0.2, 6.2),
    "Stone_A": (22.5, -5.2, 13.6),
    "Stone_B": (19.6, -3.5, 11.3),
    "Stone_C": (19.9, -4.5, 10.2),
    "Stone_D": (18.0, -4.2, 9.8),
    # 10 Nanite river boulders (Frostscape + SimpleRocks, 86-430 cm scaled to river width)
    "Rock_A": (95.5, -6.3, 44.4),
    "Rock_B": (86.0, -42.3, 88.0),
    "Rock_D": (88.8, -21.5, 62.8),
    "Rock_E": (149.8, -50.1, 86.8),
    "Simple_03": (302.2, -131.2, 270.4),
    "Simple_05": (392.0, -188.0, 376.1),
    "Simple_08": (339.5, -167.7, 345.7),
    "Simple_10": (431.2, -125.4, 297.8),
    "Simple_16": (315.0, -135.8, 286.9),
    "Simple_18": (275.3, -121.5, 228.6),
    # Driftwood, branches, trunks, exposed cutbank root stumps
    "Branch_A": (93.1, -1.0, 16.7),
    "Branch_B": (58.3, -0.1, 17.9),
    "Branch_C": (69.2, -1.8, 32.0),
    "Branch_D": (98.3, -1.1, 21.6),
    "Branch_E": (68.4, -0.4, 28.7),
    "Trunk_01": (199.8, -1.4, 11.5),
    "Trunk_02": (158.2, -0.9, 10.5),
    "Stump_2": (71.1, -4.9, 41.7),
    "Stump_3": (52.0, -9.3, 76.2),
    "Stump_6": (137.8, -23.8, 93.8),
    # Riparian plants
    "Sedge_04": (69.0, -1.2, 55.2),
    "Sedge_07": (64.6, -2.0, 84.3),
    "Sedge_09": (59.8, -1.2, 64.8),
    "Fern_A": (123.0, -3.4, 54.9),
    "Fern_B": (115.1, -2.8, 58.4),
    "Fern_C": (118.5, -2.6, 50.3),
    "Bush_A": (274.2, -4.3, 180.3),
    "Bush_D": (309.0, -17.4, 191.9),
}


def write_png16(path: Path, arr_u16: np.ndarray) -> None:
    """Write a true 16-bit single-channel big-endian grayscale PNG (no 8-bit truncation)."""
    h, w = arr_u16.shape
    be = np.ascontiguousarray(arr_u16, dtype=">u2")
    raw = bytearray()
    for row in range(h):
        raw.append(0)
        raw.extend(be[row].tobytes())

    def chunk(tag: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    ihdr = struct.pack(">IIBBBBB", w, h, 16, 0, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(bytes(raw), level=6)) + chunk(b"IEND", b"")
    path.write_bytes(png)


def _fbm_field(n: int, step: float, seed: int) -> Tuple[np.ndarray, np.ndarray]:
    """Multi-scale non-periodic organic noise fields using prime-ratio wavelengths."""
    rng = np.random.default_rng(seed)

    def layer(wavelength_m: float) -> np.ndarray:
        k = max(8, round(n * step / wavelength_m))
        return ndi.zoom(rng.standard_normal((k, k), dtype=np.float32), n / k, order=3)

    macro = 0.55 * layer(211.0) + 0.32 * layer(83.0) + 0.13 * layer(37.0)
    detail = 0.58 * layer(53.0) + 0.30 * layer(23.0) + 0.12 * layer(13.0)
    return macro.astype(np.float32), detail.astype(np.float32)


def compute_smooth_water_z(surf: np.ndarray, wet: np.ndarray, out_dist: np.ndarray) -> np.ndarray:
    """Extrapolate a smooth, staircase-free planar water elevation across channels and banks.

    Uses weighted Gaussian diffusion of the actual free-surface elevation so narrow
    diagonal creeks get a continuous smooth plane without 7.87 m pixel-step lobes.
    """
    valid = np.isfinite(surf)
    _, near_idx = ndi.distance_transform_edt(~valid, return_indices=True)
    nearest = surf[near_idx[0], near_idx[1]].astype(np.float32)

    # Smooth water surface lightly along the channel & bank rim to eliminate vertex-step jitter
    w_wet = np.where(wet, 1.0, np.where(valid, 0.45, 0.05)).astype(np.float32)
    num = ndi.gaussian_filter(nearest * w_wet, sigma=1.65)
    den = ndi.gaussian_filter(w_wet, sigma=1.65)
    smooth = (num / np.maximum(den, 1e-4)).astype(np.float32)

    # Keep exact water elevation inside wide pools, blend smoothly at narrow creeks & banks
    blend = np.where(valid, 0.65, 1.0).astype(np.float32)
    out = nearest * (1.0 - blend) + smooth * blend
    # Second light smoothing pass outside wet cells guarantees zero diagonal staircasing
    out_smooth = ndi.gaussian_filter(out, sigma=1.15)
    return np.where(wet, out, out_smooth).astype(np.float32)


def compute_hydrology(
    bed: np.ndarray,
    surf: np.ndarray,
    depth: np.ndarray,
    vx: np.ndarray,
    vy: np.ndarray,
    step: float = STEP,
) -> Dict[str, np.ndarray]:
    """Derive coordinate-independent river geomorphology fields from baked water data."""
    n = len(bed)
    wet = depth > 0
    speed = np.hypot(vx, vy).astype(np.float32)

    in_dist = ndi.distance_transform_edt(wet).astype(np.float32) * step
    out_dist = ndi.distance_transform_edt(~wet).astype(np.float32) * step

    # Local channel half-width estimate (propagated smoothly across channel + banks)
    hw_core = ndi.maximum_filter(in_dist, size=7)
    half_width = ndi.gaussian_filter(hw_core, sigma=2.2)

    # Unit downstream tangent field T = (fx, fy)
    fx = np.where(wet & (speed > 0.02), vx / np.maximum(speed, 1e-4), 0.0).astype(np.float32)
    fy = np.where(wet & (speed > 0.02), vy / np.maximum(speed, 1e-4), 0.0).astype(np.float32)
    w_smooth = ndi.gaussian_filter(wet.astype(np.float32), sigma=2.8)
    sfx = ndi.gaussian_filter(fx, sigma=2.8) / np.maximum(w_smooth, 0.05)
    sfy = ndi.gaussian_filter(fy, sigma=2.8) / np.maximum(w_smooth, 0.05)
    smag = np.hypot(sfx, sfy)

    # Flow direction coherence drops where tributaries converge
    coherence = np.where(wet, clip(smag), 1.0).astype(np.float32)
    confluence_raw = clip((0.92 - coherence) / 0.32) * ramp((speed - 0.25) / 0.35) * ramp((half_width - 8.0) / 8.0)
    confluence = ndi.gaussian_filter(confluence_raw, sigma=1.6)

    tx = np.where(smag > 0.05, sfx / np.maximum(smag, 1e-4), 0.0).astype(np.float32)
    ty = np.where(smag > 0.05, sfy / np.maximum(smag, 1e-4), 0.0).astype(np.float32)

    # Curvature vector K = (T . grad) T always points toward inner bend (center of curvature)
    dtx_dy, dtx_dx = np.gradient(tx, step)
    dty_dy, dty_dx = np.gradient(ty, step)
    kx = tx * dtx_dx + ty * dtx_dy
    ky = tx * dty_dx + ty * dty_dy
    curv_mag = np.hypot(kx, ky).astype(np.float32)

    # Bankward unit vector B = -grad(in_dist) inside water, +grad(out_dist) on land
    signed_dist = np.where(wet, -in_dist, out_dist).astype(np.float32)
    gdy, gdx = np.gradient(ndi.gaussian_filter(signed_dist, sigma=1.4), step)
    gmag = np.maximum(np.hypot(gdx, gdy), 1e-4)
    bx, by = (gdx / gmag).astype(np.float32), (gdy / gmag).astype(np.float32)

    # Positive on INNER bend (point bar), negative on OUTER bend (cutbank / deep thalweg)
    bend_sign = (bx * kx + by * ky).astype(np.float32)
    bend_strength = np.tanh(bend_sign * 220.0).astype(np.float32)

    # Smooth staircase-free water elevation plane across channels and banks
    smooth_water_z = compute_smooth_water_z(surf, wet, out_dist)
    height_above_water = (bed - smooth_water_z).astype(np.float32)

    # Water surface slope & terrain slope
    gsy, gsx = np.gradient(ndi.gaussian_filter(smooth_water_z, sigma=1.5), step)
    water_slope = np.where(wet, np.hypot(gsx, gsy), 0.0).astype(np.float32)
    bgy, bgx = np.gradient(bed, step)
    terrain_slope = np.hypot(bgx, bgy).astype(np.float32)

    riffle_noise, fine_noise = _fbm_field(n, step, seed=77193)

    # Riffle score: fast + shallower/steeper + organic longitudinal alternation
    riffle_wave = np.clip(0.5 + 0.42 * riffle_noise + 0.22 * fine_noise, 0.0, 1.0).astype(np.float32)
    riffle = (
        wet.astype(np.float32)
        * ramp((speed - 0.72) / 0.65)
        * (0.40 + 0.60 * ramp((1.85 - depth) / 1.25))
        * (0.35 + 0.65 * riffle_wave + 1.8 * ramp((water_slope - 0.004) / 0.015))
    )
    riffle = clip(riffle).astype(np.float32)

    # Quiet backwater / silt pool score
    backwater = (
        wet.astype(np.float32)
        * ramp((0.46 - speed) / 0.30)
        * ramp((depth - 0.20) / 0.50)
    )
    backwater = ndi.gaussian_filter(backwater, sigma=1.4).astype(np.float32)

    # Rocky mountain creek score
    creek = (
        wet.astype(np.float32)
        * (
            ramp((15.5 - half_width) / 8.0) * ramp((speed - 0.52) / 0.55)
            + ramp((water_slope - 0.008) / 0.018) * ramp((speed - 0.68) / 0.50)
        )
    )
    creek = clip(creek).astype(np.float32)

    return dict(
        wet=wet,
        speed=speed,
        in_dist=in_dist,
        out_dist=out_dist,
        half_width=half_width,
        tx=tx,
        ty=ty,
        bx=bx,
        by=by,
        curv_mag=curv_mag,
        bend_strength=bend_strength,
        nearest_surf=smooth_water_z,
        height_above_water=height_above_water,
        water_slope=water_slope,
        terrain_slope=terrain_slope,
        riffle_noise=riffle_noise,
        fine_noise=fine_noise,
        riffle=riffle,
        backwater=backwater,
        confluence=confluence,
        creek=creek,
    )


def build_protection_mask(n: int, step: float = STEP, half: int = HALF) -> np.ndarray:
    """Cells where physical bed elevation and water flow MUST remain untouched."""
    prot = np.zeros((n, n), dtype=bool)
    axis_m = (np.arange(n, dtype=np.float32) - half) * step
    x, y = axis_m[None, :], axis_m[:, None]

    # 1. Vistas, overlooks, spring pond, and cascade chutes
    vx0, vx1, vy0, vy1 = VISTAS_PROTECT_BOX_M
    prot |= (x >= vx0) & (x <= vx1) & (y >= vy0) & (y <= vy1)

    # 2. Confluence test vertex (2809, 1550) + buffer so Hunt.Water.BigHole.Confluence stays exact
    ci, cj = CONFLUENCE_VERTEX
    r = CONFLUENCE_PROTECT_CELLS
    prot[max(0, cj - r) : min(n, cj + r + 1), max(0, ci - r) : min(n, ci + r + 1)] = True

    # 3. Player start clearing
    sx, sy = PLAYER_START_M
    prot |= np.hypot(x - sx, y - sy) < 48.0

    # 4. Perimeter mountain rim margin
    edge = 16000.0 - np.maximum(np.abs(x), np.abs(y))
    prot |= edge < 2200.0
    return prot


def compute_vector_stream_distance(
    wet: np.ndarray,
    step: float = STEP,
    half: int = HALF,
) -> Tuple[np.ndarray, np.ndarray]:
    """Compute sub-centimetre continuous Euclidean distance (metres) from every near-stream
    Landscape vertex to the NHD vector centerlines (`flow.geojson`).

    Eliminates 7.874 m diagonal raster staircasing on narrow/shallow creeks.
    Returns (vec_dist_m, vec_is_permanent) on (N, N).
    """
    import geopandas as gpd
    import shapely

    n = len(wet)
    _, _, tf = layout(CFG)
    lines = gpd.read_file(ROOT / "flow.geojson").to_crs(CFG["epsg"])

    def sample_pts(geom_series) -> np.ndarray:
        if len(geom_series) == 0:
            return np.empty((0, 2), dtype=np.float32)
        seg = geom_series.segmentize(1.5)
        xy = shapely.get_coordinates(seg)
        u, v = (~tf) * (xy[:, 0], xy[:, 1])
        xm = (u - half) * step
        ym = (v - half) * step
        return np.column_stack((xm, ym)).astype(np.float32)

    all_pts = sample_pts(lines.geometry)
    perm_pts = sample_pts(lines.geometry[lines.fcode == 46006])

    tree_all = cKDTree(all_pts)
    tree_perm = cKDTree(perm_pts) if len(perm_pts) else None

    # Only query within ~64 m of existing wet cells (fast ~1.5 s across 32x32 km)
    band = ndi.binary_dilation(wet, iterations=8)
    jj, ii = np.nonzero(band)
    q_pts = np.column_stack(((ii - half) * step, (jj - half) * step)).astype(np.float32)

    dist_all, _ = tree_all.query(q_pts, workers=-1)
    vec_dist = np.full((n, n), 999.0, dtype=np.float32)
    vec_dist[jj, ii] = dist_all.astype(np.float32)

    vec_perm = np.zeros((n, n), dtype=np.float32)
    if tree_perm is not None:
        dist_p, _ = tree_perm.query(q_pts, workers=-1)
        vec_perm[jj, ii] = (dist_p <= dist_all + 2.5).astype(np.float32)

    return vec_dist, vec_perm


def sculpt_riverbed(
    bed: np.ndarray,
    surf: np.ndarray,
    depth: np.ndarray,
    vx: np.ndarray,
    vy: np.ndarray,
    hydro: Dict[str, np.ndarray],
    prot: np.ndarray,
    active_mask: np.ndarray | None = None,
    vec_dist: np.ndarray | None = None,
    vec_perm: np.ndarray | None = None,
) -> Tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """Deepen all rivers & creeks and erase 7.874 m diagonal sawtooth ovals on narrow/shallow creeks.

    - Wide rivers (`hw > 14 m`): deep outer thalweg (up to 4.35 m), natural inner meander point bars,
      physical underwater slope cap, and untouched outermost shoreline ring.
    - Narrow/shallow creeks (`hw <= 14 m`, when `vec_dist` is provided): continuous sub-pixel
      vector-distance trough (`W_wet ~ 9.5..14.5 m` = 2.4-3.7 vertices wide, `D_center ~ 1.65..2.55 m`
      deep!) with gentle C2 Hermite bank shoulders (`+12..19 m`) that completely erase the legacy
      `sigma=0.63 px` 1-vertex sawtooth ovals while guarding against sidehill water spill.
    """
    wet = hydro["wet"]
    hw = hydro["half_width"]
    bend = hydro["bend_strength"]
    in_d = hydro["in_dist"]
    rif_n = hydro["riffle_noise"]
    fine_n = hydro["fine_noise"]
    speed = hydro["speed"]
    smooth_surf = hydro["nearest_surf"]

    # Smooth fade around protected zones (Confluence test point, Vistas/Cascade, Player Start, rim)
    prot_fade = ramp((ndi.distance_transform_edt(~prot).astype(np.float32) * STEP - 8.0) / 36.0)
    if active_mask is not None:
        active_fade = clip(ndi.gaussian_filter(active_mask.astype(np.float32), sigma=2.0))
        prot_fade = prot_fade * active_fade

    # --- PART A: Wide & medium rivers (existing wet interior, exact shoreline ring preserved) ---
    wet_weight = wet.astype(np.float32) * prot_fade
    wide_shore_guard = ramp((in_d - STEP * 1.02) / (STEP * 1.15))
    creek_blend = ramp((10.5 - hw) / 5.0)
    creek_core = ndi.gaussian_filter(wet.astype(np.float32), sigma=0.90)
    creek_guard = ramp((creek_core - 0.28) / 0.40) * ramp(np.maximum(depth, 0.0) / 0.13)
    shore_guard = wide_shore_guard * (1.0 - creek_blend) + np.maximum(wide_shore_guard, creek_guard * 0.88) * creek_blend

    core_factor = np.clip(0.58 + 0.42 * ramp(in_d / np.maximum(hw * 0.55, STEP)), 0.52, 1.0)
    tier_deepen = (
        0.82
        + 0.78 * ramp((hw - 6.5) / 9.5)
        + 0.82 * ramp((hw - 15.0) / 14.0)
    )
    organic_mod = 1.0 + 0.22 * np.tanh(rif_n * 0.9) + 0.12 * np.tanh(fine_n)
    inner_bar_relief = 1.0 - 0.82 * np.clip(bend, 0.0, 1.0) * ramp((hw - 10.0) / 7.5)
    base_deepen = -tier_deepen * core_factor * shore_guard * organic_mod * inner_bar_relief

    wide_w = ramp((hw - 10.0) / 7.5)
    asym_delta = bend * (1.75 + 0.42 * ramp((hw - 16.0) / 12.0)) * wide_shore_guard * wide_w
    pool_riffle = np.tanh(rif_n * 0.9) * 0.44 * wide_shore_guard * ramp((speed - 0.28) / 0.42) * wide_w

    raw_delta = (base_deepen + asym_delta + pool_riffle) * wet_weight
    post_wide_guard = ramp((in_d - STEP * 1.01) / (STEP * 0.40))
    post_guard = post_wide_guard * (1.0 - creek_blend) + np.clip(shore_guard * 1.25, 0.0, 1.0) * creek_blend
    smooth_delta = ndi.gaussian_filter(raw_delta, sigma=1.10) * wet_weight * post_guard

    wide_slope_cap = np.maximum(0.0, (in_d - STEP * 1.01) * 0.23)
    creek_slope_cap = 0.65 * creek_guard
    slope_cap = wide_slope_cap * (1.0 - creek_blend) + np.maximum(wide_slope_cap, creek_slope_cap) * creek_blend

    max_raise = np.maximum(0.0, depth - 0.22)
    max_lower = np.minimum(np.maximum(0.0, 4.35 - np.maximum(depth, 0.0)), slope_cap)
    clamped_delta = np.clip(smooth_delta, -max_lower, max_raise)
    clamped_delta[prot] = 0.0

    # --- PART B: Continuous Vector-Distance Smoothing & Deepening of Shallow/Narrow Creeks ---
    # Completely replaces the jagged 1-vertex `sigma=0.63px` sawtooth trench with a silky-smooth
    # deep U-channel (2.4-3.6 vertices wide, 1.6-2.5 m deep) and gentle sloping natural banks!
    if vec_dist is not None:
        # Regional smooth valley terrain (sigma=2.6 cells = 20.5m erases all 7.87m sawtooth bumps
        # while preserving real hills and valley slopes!)
        z_smooth_ref = ndi.gaussian_filter(bed, sigma=2.6).astype(np.float32)
        rgy, rgx = np.gradient(ndi.gaussian_filter(bed, sigma=4.2), STEP)
        regional_slope = np.hypot(rgx, rgy).astype(np.float32)

        # Target narrow/shallow streams (hw <= 14.5 m) where terrain isn't a steep ravine cliff!
        narrow_mask = (
            ramp((15.0 - hw) / 4.5)
            * ramp((0.12 - regional_slope) / 0.06)
            * ramp((0.20 - hydro["terrain_slope"]) / 0.11)
            * prot_fade
        )
        # Protect wide river outer banks (never encroach on wide river shoreline rings!)
        wide_wet = wet & (hw > 14.5)
        wide_buf = ndi.distance_transform_edt(~wide_wet).astype(np.float32) * STEP
        narrow_mask *= ramp((wide_buf - 16.0) / 14.0)

        # Also restrict strictly to active wet reaches (avoid carving dry ghost lines outside active rivers)
        active_reach = ramp((26.0 - hydro["out_dist"]) / 14.0)
        narrow_mask *= active_reach

        # Smooth, non-periodic organic channel width & depth modulation (wavelengths 53-211 m!)
        perm_f = vec_perm if vec_perm is not None else np.full_like(bed, 0.5)
        w_mod = 1.0 + 0.20 * np.tanh(rif_n * 0.95) + 0.10 * np.tanh(fine_n * 0.85)
        # Gentle valley floor gets lush 9.5..14.5 m half-width (19-29 m wide = 2.4-3.7 vertices -> zero sawtooth!);
        # gently narrows on foothills (slope 0.05..0.14) so water never spills over downhill rim!
        slope_narrow = 1.0 - 0.34 * ramp((regional_slope - 0.035) / 0.09)
        w_wet = np.clip((9.4 + 2.4 * perm_f) * w_mod * slope_narrow, 8.2, 15.2).astype(np.float32)
        bank_span = np.clip((14.5 + 3.5 * perm_f) * (1.0 + 0.18 * np.tanh(fine_n)), 11.0, 21.0).astype(np.float32)
        w_bank = w_wet + bank_span

        # Deep natural channel thalweg: 1.65 - 2.60 m deep!
        d_mod = 1.0 + 0.20 * np.tanh(rif_n * 1.0) + 0.11 * np.tanh(fine_n * 0.9)
        d_center = np.clip((1.82 + 0.44 * perm_f) * d_mod * (1.0 - 0.22 * ramp((regional_slope - 0.05) / 0.08)), 1.35, 2.75).astype(np.float32)

        # Smooth C2 water plane along narrow creeks: stay slightly below smooth valley banks so water
        # rests naturally inside its terraced banks without spilling onto flat meadow!
        creek_water_z = np.minimum(smooth_surf, z_smooth_ref - 0.16).astype(np.float32)
        creek_water_z = ndi.gaussian_filter(creek_water_z, sigma=1.8).astype(np.float32)
        # Anchor water Z smoothly to actual original water elevation on existing wet centerline
        creek_water_z = np.where(wet & np.isfinite(surf), 0.45 * surf + 0.55 * creek_water_z, creek_water_z).astype(np.float32)
        creek_water_z = ndi.gaussian_filter(creek_water_z, sigma=1.2).astype(np.float32)

        # Sub-pixel continuous cross-section profile z_target(vec_dist):
        # 1) Inside channel (d < w_wet): smooth rounded U-shaped deep riverbed!
        u_in = np.clip(vec_dist / np.maximum(w_wet, 1.0), 0.0, 1.0)
        # Rounded river trough: flat-ish deep center, smooth curved rise toward waterline
        trough_shape = np.power(np.maximum(0.0, 1.0 - u_in * u_in), 1.12).astype(np.float32)
        z_in = creek_water_z - d_center * trough_shape

        # 2) Gentle bank shoulder (w_wet <= d < w_bank): smooth C2 cubic ramp from waterline to valley ground!
        # Guarantee bank smoothly rises above creek_water_z by at least +0.25..+0.90 m so water stays cleanly contained!
        bank_top = np.maximum(z_smooth_ref, creek_water_z + 0.32 + 0.28 * ramp((bank_span - 11.0) / 10.0))
        t_bank = ramp((vec_dist - w_wet) / np.maximum(bank_span, 1.0))
        z_bank = creek_water_z + (bank_top - creek_water_z) * t_bank

        z_profile = np.where(vec_dist < w_wet, z_in, z_bank).astype(np.float32)

        # Blend smoothly across the creek corridor (1.0 inside w_wet + inner bank, fading to 0 at w_bank)
        corridor_w = (1.0 - ramp((vec_dist - (w_wet + 0.35 * bank_span)) / np.maximum(0.65 * bank_span, 1.0))) * narrow_mask
        corridor_w = np.clip(corridor_w, 0.0, 1.0)
        # Keep any already-wide-river part untouched by Part B, and strictly clamp physical cut/fill bounds!
        creek_delta = np.clip((z_profile - bed) * corridor_w, -3.15, 0.90)
        creek_delta = ndi.gaussian_filter(creek_delta, sigma=0.65) * np.clip(corridor_w * 1.4, 0.0, 1.0)
        creek_delta = np.clip(creek_delta, -3.15, 0.90)

        # Combine Part A (wide rivers) + Part B (smoothed deep narrow creeks) seamlessly!
        # On narrow creeks where corridor_w is active, Part B supersedes Part A's shallow cut!
        combined_delta = clamped_delta * (1.0 - corridor_w) + creek_delta
        combined_delta[prot] = 0.0
    else:
        combined_delta = clamped_delta
        corridor_w = np.zeros_like(bed, dtype=np.float32)
        creek_water_z = smooth_surf

    # Quantize strictly to Landscape R16 increment DZ
    dz_steps = np.rint(combined_delta / DZ).astype(np.int32)
    dz_steps[prot] = 0
    if vec_dist is None:
        dz_steps[~wet] = 0
    delta_m = dz_steps.astype(np.float32) * DZ

    bed_new = (bed + delta_m).astype(np.float32)

    # Synchronize water surface & depth cleanly across BOTH wide rivers AND newly smoothed/widened creeks!
    if vec_dist is not None:
        # Where Part B carved a smooth creek, water plane is creek_water_z; elsewhere keep original surf!
        in_smooth_creek = (corridor_w > 0.25) & (vec_dist <= w_wet + STEP * 1.15) & (~prot)
        # Ensure original wet cells ALWAYS keep finite surf
        surf_new = np.where(
            in_smooth_creek,
            np.where(np.isfinite(surf) & (corridor_w < 0.70), surf * (1.0 - corridor_w) + creek_water_z * corridor_w, creek_water_z),
            surf,
        ).astype(np.float32)
        # Never modify protected cells
        surf_new = np.where(prot, surf, surf_new).astype(np.float32)
        depth_new = np.where(np.isfinite(surf_new), surf_new - bed_new, -1.0).astype(np.float32)
        # Guarantee zero accidental dry-side water spill outside w_wet + 2m on smoothed creeks
        outside_creek = in_smooth_creek & (~wet) & (vec_dist > w_wet + 1.5)
        depth_new = np.where(outside_creek, np.minimum(depth_new, -0.05), depth_new).astype(np.float32)
        # Guarantee existing wet cells inside wide rivers never pop dry
        depth_new = np.where(wet & (~in_smooth_creek), np.maximum(depth_new, 0.12), depth_new).astype(np.float32)
        surf_new = np.where(wet & (~in_smooth_creek), bed_new + depth_new, surf_new).astype(np.float32)
        wet_new = depth_new > 0.0
    else:
        surf_new = surf.copy()
        depth_new = np.where(np.isfinite(surf_new), surf_new - bed_new, depth).astype(np.float32)
        wet_new = wet

    # Synchronize flow velocity physically with deepened channels & newly widened creek cells
    if vec_dist is not None:
        # Propagate smooth downstream velocity from nearest original wet vertex to newly widened creek vertices!
        _, near_w = ndi.distance_transform_edt(~wet, return_indices=True)
        vx_base = np.where(wet, vx, vx[near_w[0], near_w[1]]).astype(np.float32)
        vy_base = np.where(wet, vy, vy[near_w[0], near_w[1]]).astype(np.float32)
        # Lightly smooth velocity across widened creeks so flow vectors glide smoothly along curves
        vx_sm = ndi.gaussian_filter(vx_base, sigma=1.15)
        vy_sm = ndi.gaussian_filter(vy_base, sigma=1.15)
        use_sm = wet_new & (corridor_w > 0.35) & (~prot)
        vx_work = np.where(use_sm, vx_sm, vx_base).astype(np.float32)
        vy_work = np.where(use_sm, vy_sm, vy_base).astype(np.float32)
        # Ensure gentle healthy flow speed (0.35..1.45 m/s) in deepened smooth creeks
        sp_w = np.hypot(vx_work, vy_work)
        boost_slow = np.where(use_sm & (sp_w > 0.02) & (sp_w < 0.42), 0.42 / np.maximum(sp_w, 0.05), 1.0)
        vx_work *= boost_slow
        vy_work *= boost_slow
    else:
        vx_work, vy_work = vx, vy

    vel_scale = np.ones_like(speed, dtype=np.float32)
    outer_boost = np.clip(-bend, 0.0, 1.0) * 0.18 * wide_shore_guard * wide_w
    inner_slow = np.clip(bend, 0.0, 1.0) * 0.25 * wide_shore_guard * wide_w
    depth_ratio = np.clip(depth_new / np.maximum(depth, 0.15), 0.55, 2.0)
    pool_calming = np.clip((1.0 - depth_ratio) * 0.12, -0.14, 0.16)
    vel_scale += (outer_boost - inner_slow + pool_calming) * wet_weight
    vel_scale = np.clip(vel_scale, 0.58, 1.32)
    vel_scale[prot] = 1.0

    vx_new = np.where(wet_new, vx_work * vel_scale, 0.0).astype(np.float32)
    vy_new = np.where(wet_new, vy_work * vel_scale, 0.0).astype(np.float32)
    if vec_dist is not None:
        vx_new = np.where(prot, vx, vx_new).astype(np.float32)
        vy_new = np.where(prot, vy, vy_new).astype(np.float32)
        return dz_steps, bed_new, surf_new, depth_new, vx_new, vy_new
    return dz_steps, bed_new, depth_new, vx_new, vy_new


class _SpatialPoisson:
    """Fast 2D grid hash rejecting overlapping or systematically spaced placements."""

    def __init__(self, cell_m: float):
        self.inv = 1.0 / max(0.05, cell_m)
        self.cells: Dict[Tuple[int, int], List[Tuple[float, float, float]]] = {}

    def try_insert(self, x: float, y: float, min_dist_m: float) -> bool:
        gx, gy = int(math.floor(x * self.inv)), int(math.floor(y * self.inv))
        r_cells = max(1, int(math.ceil(min_dist_m * self.inv)))
        for dy in range(-r_cells, r_cells + 1):
            for dx in range(-r_cells, r_cells + 1):
                pts = self.cells.get((gx + dx, gy + dy))
                if not pts:
                    continue
                for px, py, pr in pts:
                    d_min = max(min_dist_m, pr)
                    if (x - px) ** 2 + (y - py) ** 2 < d_min * d_min:
                        return False
        self.cells.setdefault((gx, gy), []).append((x, y, min_dist_m))
        return True


def generate_river_details(
    bed: np.ndarray,
    surf: np.ndarray,
    depth: np.ndarray,
    vx: np.ndarray,
    vy: np.ndarray,
    hydro: Dict[str, np.ndarray],
    existing_outcrops: np.ndarray,
    showcase_only: bool = False,
) -> Tuple[Dict[str, Dict[str, List[List[float]]]], List[Tuple[float, float, float, float, float]]]:
    """Continuous, Poisson-filtered, non-repeating river rock, boulder, cobble, driftwood,
    root-stump, and riparian plant generator across ALL rivers and creeks.

    Zero grid-cell periodicity: cluster centers are sampled continuously across the
    wet channel and immediate bank, modulated by multi-scale irrational fBM noise,
    rejected via Poisson minimum-spacing, and varied across 21 Nanite rock meshes x 4 tones.
    """
    wet = hydro["wet"]
    out_d = hydro["out_dist"]
    hw = hydro["half_width"]
    speed = hydro["speed"]
    bend = hydro["bend_strength"]
    smooth_surf = hydro["nearest_surf"]
    slope = hydro["terrain_slope"]
    riffle = hydro["riffle"]
    backwater = hydro["backwater"]
    confluence = hydro["confluence"]
    creek = hydro["creek"]
    tx = hydro["tx"]
    ty = hydro["ty"]
    fine_n = hydro["fine_noise"]
    rif_n = hydro["riffle_noise"]

    tiles: Dict[str, Dict[str, List[List[float]]]] = {}
    boulder_wakes: List[Tuple[float, float, float, float, float]] = []

    def in_showcase(xm: float, ym: float) -> bool:
        for x0, x1, y0, y1 in SHOWCASE_BOXES_M:
            if x0 <= xm <= x1 and y0 <= ym <= y1:
                return True
        return False

    def in_cascade_core(xm: float, ym: float) -> bool:
        return (3220.0 <= xm <= 3628.0) and (-1140.0 <= ym <= -815.0)

    def in_overlook_cone(xm: float, ym: float) -> bool:
        for ox, oy, yaw in [(3505.0, -1095.0, -28.0), (3500.0, -840.0, 36.0)]:
            th = math.radians(yaw)
            r = (xm - ox) * math.cos(th) + (ym - oy) * math.sin(th)
            s = (ym - oy) * math.cos(th) - (xm - ox) * math.sin(th)
            if -55.0 < r < 230.0 and abs(s) < 35.0 + 0.72 * max(0.0, r):
                return True
        return False

    def sample_ground(xm: float, ym: float) -> Tuple[float, float, float, float]:
        """Exact Landscape triangle height, gradient (gx, gy), and smooth water Z."""
        u = xm / STEP + HALF
        v = ym / STEP + HALF
        ix = max(1, min(N - 3, int(u)))
        iy = max(1, min(N - 3, int(v)))
        a, b = u - ix, v - iy
        h = float(
            (1.0 - max(a, b)) * bed[iy, ix]
            + abs(a - b) * bed[iy + (1 if b > a else 0), ix + (1 if a >= b else 0)]
            + min(a, b) * bed[iy + 1, ix + 1]
        )
        wz = float(
            (1.0 - a) * (1.0 - b) * smooth_surf[iy, ix]
            + a * (1.0 - b) * smooth_surf[iy, ix + 1]
            + (1.0 - a) * b * smooth_surf[iy + 1, ix]
            + a * b * smooth_surf[iy + 1, ix + 1]
        )
        gx = float((bed[iy, ix + 1] - bed[iy, ix - 1]) / (2.0 * STEP))
        gy = float((bed[iy + 1, ix] - bed[iy - 1, ix]) / (2.0 * STEP))
        return h, gx, gy, wz

    def add_instance(
        bucket: str,
        mesh_key: str,
        xm: float,
        ym: float,
        target_xy_cm: float,
        z_aspect: float,
        embed_frac: float,
        yaw_deg: float,
        tilt_deg: float,
        rng: np.random.Generator,
        align_slope: float = 0.45,
        allow_tumble: bool = False,
    ) -> None:
        if xm < -15800.0 or xm > 15800.0 or ym < -15800.0 or ym > 15800.0:
            return
        if in_cascade_core(xm, ym):
            return
        if abs(xm - PLAYER_START_M[0]) < 16.0 and abs(ym - PLAYER_START_M[1]) < 16.0:
            return
        h_m, gx, gy, _ = sample_ground(xm, ym)
        xy_nat, min_z_nat, dz_nat = MESH_SPECS[mesh_key]
        s_xy = target_xy_cm / max(1.0, xy_nat)
        # Natural water-worn proportions (avoid boxy stretched-brick aspect ratios!)
        sx = s_xy * float(rng.uniform(0.84, 1.18))
        sy = s_xy * float(rng.uniform(0.84, 1.18))
        sz = s_xy * z_aspect * float(rng.uniform(0.80, 1.18))

        rad = math.radians(yaw_deg)
        slope_fwd = gx * math.cos(rad) + gy * math.sin(rad)
        slope_side = -gx * math.sin(rad) + gy * math.cos(rad)
        if allow_tumble and rng.random() < 0.25:
            # Closed-volume boulders rotated on another resting face look like totally different rocks
            pitch = float(rng.uniform(-45.0, 45.0))
            roll = float(rng.uniform(-45.0, 45.0))
        else:
            pitch = max(-38.0, min(38.0, math.degrees(math.atan(slope_fwd)) * align_slope + float(rng.uniform(-tilt_deg, tilt_deg))))
            roll = max(-38.0, min(38.0, -math.degrees(math.atan(slope_side)) * align_slope + float(rng.uniform(-tilt_deg, tilt_deg))))

        z_cm = h_m * 100.0 - (min_z_nat + embed_frac * dz_nat) * sz
        ti = max(0, min(15, int((xm + 16000.0) // 2000.0)))
        tj = max(0, min(15, int((ym + 16000.0) // 2000.0)))
        key = f"{tj:02}_{ti:02}"
        row = [
            round(xm * 100.0, 2),
            round(ym * 100.0, 2),
            round(z_cm, 2),
            round(yaw_deg, 2),
            round(pitch, 2),
            round(roll, 2),
            round(sx, 4),
            round(sy, 4),
            round(sz, 4),
        ]
        tiles.setdefault(key, {}).setdefault(bucket, []).append(row)

    # Candidate corridor: ALL rivers, smoothed deep creeks, riffles, and wide gradual banks (up to 18 m)!
    axis_m = (np.arange(N, dtype=np.float32) - HALF) * STEP
    xm_grid, ym_grid = axis_m[None, :], axis_m[:, None]
    edge = 16000.0 - np.maximum(np.abs(xm_grid), np.abs(ym_grid))
    visible_wet = wet & ((depth <= 2.45) | (hw <= 15.0) | (riffle > 0.18))
    corridor = (visible_wet | (out_d <= 14.0)) & (edge > 2200.0)

    # Multi-scale prime-ratio organic rocky-bank field (wavelengths 337m, 149m, 61m, 23m)
    # Completely uncorrelated with grid or creek bends -> truly random stony vs grassy/silty banks!
    rng_sb = np.random.default_rng(448921)
    stony_bank_field = np.zeros((N, N), dtype=np.float32)
    for wl_m, w_s in ((337.0, 0.44), (149.0, 0.30), (61.0, 0.18), (23.0, 0.08)):
        ks = max(8, round(N * STEP / wl_m))
        stony_bank_field += ndi.zoom(rng_sb.standard_normal((ks, ks), dtype=np.float32), N / ks, order=3) * np.float32(w_s)

    if showcase_only:
        sc_mask = np.zeros((N, N), dtype=bool)
        for x0, x1, y0, y1 in SHOWCASE_BOXES_M:
            sc_mask |= (xm_grid >= x0) & (xm_grid <= x1) & (ym_grid >= y0) & (ym_grid <= y1)
        corridor &= sc_mask

    cobble_keys = (
        "Cobble_01", "Cobble_05", "Cobble_06", "Cobble_07", "Cobble_08",
        "Cobble_10", "Cobble_12", "Stone_A", "Stone_B", "Stone_C", "Stone_D",
    )
    boulder_keys = (
        "Rock_A", "Rock_B", "Rock_D", "Rock_E",
        "Simple_03", "Simple_05", "Simple_08", "Simple_10", "Simple_16", "Simple_18",
    )
    branch_keys = ("Branch_A", "Branch_B", "Branch_C", "Branch_D", "Branch_E")
    sedge_keys = ("Sedge_04", "Sedge_07", "Sedge_09")
    fern_keys = ("Fern_A", "Fern_B", "Fern_C")

    def pick_stone_tone(p_haw: float, rng: np.random.Generator, allow_warm: bool = True) -> str:
        """Organic non-uniform stone color transition from wet dark submerged to weathered bank."""
        r = float(rng.random())
        if p_haw <= 0.16:
            return "Wet" if r < 0.84 else "Slate"
        if p_haw <= 0.55:
            if r < 0.28:
                return "Wet"
            if r < 0.78:
                return "Slate"
            return "Warm" if (allow_warm and r > 0.90) else "Light"
        if r < 0.45:
            return "Slate"
        if allow_warm and r > 0.84:
            return "Warm"
        return "Light"

    cells_per_tile = (N - 1) // 16  # 254 cells = 2000 m
    for tj in range(16):
        j0, j1 = tj * cells_per_tile, min(N - 2, (tj + 1) * cells_per_tile)
        x_tile0 = (0 - HALF) * STEP  # unused placeholder
        y_min_tile = (j0 - HALF) * STEP
        y_max_tile = (j1 - HALF) * STEP
        for ti in range(16):
            i0, i1 = ti * cells_per_tile, min(N - 2, (ti + 1) * cells_per_tile)
            sub_mask = corridor[j0:j1, i0:i1]
            wet_cells_count = int(sub_mask.sum())
            if wet_cells_count == 0:
                continue

            x_min_tile = (i0 - HALF) * STEP
            x_max_tile = (i1 - HALF) * STEP

            # Deterministic tile-local RNG & Poisson rejection hashes (zero grid periodicity!)
            rng = np.random.default_rng([931477, tj, ti])
            boulder_poisson = _SpatialPoisson(cell_m=1.2)
            cobble_poisson = _SpatialPoisson(cell_m=0.35)
            wood_poisson = _SpatialPoisson(cell_m=3.0)

            # Continuous random sampling across the ENTIRE valley (NOT restricted to 2 tiny boxes!)
            # Completely decoupled from the 7.874m grid lattice -> ZERO periodic spacing!
            corridor_area_m2 = wet_cells_count * (STEP * STEP)
            tile_is_hero = any(
                (x_max_tile >= x0 and x_min_tile <= x1 and y_max_tile >= y0 and y_min_tile <= y1)
                for x0, x1, y0, y1 in SHOWCASE_BOXES_M
            )
            # Rich valley-wide sampling so EVERY explored creek/riverbank has natural random pebbles
            # while staying fast (~60s bake) and lean (~1.8-2.3M instances across 32x32 km)!
            n_probes = int(corridor_area_m2 / (24.0 if tile_is_hero else 42.0))
            n_probes = max(80, min(18000, n_probes))

            jj_c, ii_c = np.nonzero(sub_mask)
            # Balance shallow water AND natural dry-to-wet bank shoulders equally!
            cell_weights = np.where(
                wet[jj_c + j0, ii_c + i0],
                np.where(depth[jj_c + j0, ii_c + i0] <= 1.65, 2.2, 0.75),
                1.45,
            ).astype(np.float64)
            cell_weights /= cell_weights.sum()
            chosen = rng.choice(len(jj_c), size=n_probes, p=cell_weights)
            xs = (ii_c[chosen] + i0 - HALF + rng.uniform(-0.95, 0.95, size=n_probes)) * STEP
            ys = (jj_c[chosen] + j0 - HALF + rng.uniform(-0.95, 0.95, size=n_probes)) * STEP

            for xm, ym in zip(xs, ys):
                xm_f, ym_f = float(xm), float(ym)
                if in_cascade_core(xm_f, ym_f):
                    continue
                i = max(1, min(N - 2, int(round(xm_f / STEP + HALF))))
                j = max(1, min(N - 2, int(round(ym_f / STEP + HALF))))
                if existing_outcrops[j, i]:
                    continue

                h_m, _, _, wz_m = sample_ground(xm_f, ym_f)
                p_haw = h_m - wz_m  # Exact continuous height above water (negative = submerged!)
                is_submerged = p_haw <= 0.0
                water_depth = -p_haw

                od = float(out_d[j, i])
                hw_val = float(hw[j, i])
                sp_val = float(speed[j, i])
                b_val = float(bend[j, i])
                sl_val = float(slope[j, i])
                rif_val = float(riffle[j, i])
                bw_val = float(backwater[j, i])
                conf_val = float(confluence[j, i])
                crk_val = float(creek[j, i])
                fn_val = float(fine_n[j, i])
                rn_val = float(rif_n[j, i])
                sb_val = float(stony_bank_field[j, i])
                fx_val = float(tx[j, i])
                fy_val = float(ty[j, i])
                flow_yaw = math.degrees(math.atan2(fy_val, fx_val)) if (fx_val * fx_val + fy_val * fy_val) > 0.01 else float(rng.uniform(-180.0, 180.0))

                is_hero = in_showcase(xm_f, ym_f)
                # Truly non-systematic rocky-vs-grassy bank gate!
                # ~40% of stretches (sb_val < -0.15): near-zero stones (soft grassy/silty natural bank!)
                # ~35% (-0.15..+0.42): moderate scattered pebbles tapering randomly into bank grass
                # ~25% (> +0.42): rich organic pebble/cobble bars & stony shoals!
                if sb_val < -0.18:
                    stone_gate = 0.035  # rare solitary half-buried stone only
                elif sb_val < 0.38:
                    stone_gate = 0.24 + 0.58 * ((sb_val + 0.18) / 0.56)
                else:
                    stone_gate = 0.85 + 0.55 * min(1.0, (sb_val - 0.38) / 0.55)
                patch_gate = stone_gate * (0.55 + 0.45 * (0.5 + 0.5 * math.tanh(fn_val * 1.4 + rn_val * 0.6)))
                narrow_creek_w = float(clip((14.0 - hw_val) / 6.5))

                # --- 1. IN-RIVER & BANK BOULDERS (0.30 - 1.55 m) ---
                # Strictly gated by random `patch_gate` so boulders appear in irregular natural pockets, NOT everywhere!
                if (is_submerged and water_depth < 2.35) or (0.0 < p_haw < 1.15 and od < 12.5):
                    in_stream_boost = 2.15 if is_submerged else 1.10
                    b_prob = (
                        0.068
                        + 0.135 * rif_val
                        + 0.145 * crk_val
                        + 0.095 * narrow_creek_w
                        + 0.110 * conf_val
                        + 0.070 * max(0.0, -b_val)
                        + 0.055 * clip((sl_val - 0.08) / 0.24)
                    ) * in_stream_boost * patch_gate * (1.0 - 0.35 * bw_val)
                    if not is_hero:
                        b_prob *= 0.68

                    if rng.random() < b_prob:
                        max_b = min(155.0, max(52.0, hw_val * 10.5))
                        min_b = 28.0 if hw_val < 12.0 else 40.0
                        lead_cm = float(rng.uniform(min_b, max_b))
                        # Wildly variable non-periodic Poisson spacing (1.2m to 5.8m)
                        min_sep = float(rng.uniform(1.20, 5.80)) * (0.58 + 0.42 * (lead_cm / 100.0))
                        if boulder_poisson.try_insert(xm_f, ym_f, min_sep):
                            mk = boulder_keys[int(rng.integers(0, len(boulder_keys)))]
                            tone = pick_stone_tone(p_haw, rng, allow_warm=True)
                            if is_submerged and water_depth < 1.45 and (rif_val > 0.12 or crk_val > 0.10 or narrow_creek_w > 0.35 or rng.random() < 0.42):
                                target_h_cm = max(lead_cm * 0.54, (water_depth + float(rng.uniform(0.10, 0.38))) * 100.0)
                                z_asp = min(1.28, max(0.46, target_h_cm / max(36.0, lead_cm)))
                                embed = float(rng.uniform(0.32, 0.48))
                                if water_depth < lead_cm * z_asp * 0.0085:
                                    boulder_wakes.append((xm_f, ym_f, lead_cm * 0.006, fx_val, fy_val))
                            else:
                                z_asp = float(rng.uniform(0.38, 0.72))
                                embed = float(rng.uniform(0.44, 0.64))

                            cat = "Boulder" if lead_cm >= 56.0 else "BoulderSmall"
                            add_instance(
                                f"{cat}_{mk}_{tone}", mk, xm_f, ym_f,
                                target_xy_cm=lead_cm, z_aspect=z_asp, embed_frac=embed,
                                yaw_deg=float(rng.uniform(-180.0, 180.0)), tilt_deg=18.0,
                                rng=rng, allow_tumble=True,
                            )

                            # Irregular companion pebbles/cobbles wedged randomly around boulder
                            n_comp = int(rng.choice([0, 2, 4, 7, 10, 14], p=[0.14, 0.22, 0.24, 0.18, 0.13, 0.09]))
                            for _ in range(n_comp):
                                ang = float(rng.uniform(0.0, math.tau))
                                rad_m = float(rng.uniform(0.32, 2.55)) * (0.55 + 0.45 * (lead_cm / 90.0))
                                cx_m = xm_f + math.cos(ang) * rad_m + fx_val * float(rng.uniform(-0.35, 0.90))
                                cy_m = ym_f + math.sin(ang) * rad_m + fy_val * float(rng.uniform(-0.35, 0.90))
                                ch_m, _, _, cwz_m = sample_ground(cx_m, cy_m)
                                c_haw = ch_m - cwz_m
                                if c_haw > 1.15:
                                    continue
                                if rng.random() < 0.36:
                                    cmk = boulder_keys[int(rng.integers(0, len(boulder_keys)))]
                                    csz = lead_cm * float(rng.uniform(0.22, 0.52))
                                    if cobble_poisson.try_insert(cx_m, cy_m, max(0.18, csz * 0.0052)):
                                        ctone = pick_stone_tone(c_haw, rng, allow_warm=True)
                                        add_instance(
                                            f"BoulderSmall_{cmk}_{ctone}", cmk, cx_m, cy_m,
                                            target_xy_cm=csz, z_aspect=float(rng.uniform(0.38, 0.68)),
                                            embed_frac=float(rng.uniform(0.44, 0.64)),
                                            yaw_deg=float(rng.uniform(-180.0, 180.0)), tilt_deg=19.0,
                                            rng=rng, allow_tumble=True,
                                        )
                                else:
                                    cmk = cobble_keys[int(rng.integers(0, len(cobble_keys)))]
                                    csz = float(rng.uniform(11.0, 36.0))
                                    if cobble_poisson.try_insert(cx_m, cy_m, max(0.13, csz * 0.0046)):
                                        ctone = pick_stone_tone(c_haw, rng, allow_warm=False)
                                        add_instance(
                                            f"Cobble_{cmk}_{ctone}", cmk, cx_m, cy_m,
                                            target_xy_cm=csz, z_aspect=float(rng.uniform(0.40, 0.72)),
                                            embed_frac=float(rng.uniform(0.38, 0.56)),
                                            yaw_deg=flow_yaw + float(rng.uniform(-110.0, 110.0)), tilt_deg=16.0,
                                            rng=rng,
                                        )

                # --- 2. NATURAL RANDOM BANK & SHALLOW PEBBLES / COBBLES (10 - 38 cm) ---
                # Appears naturally on stony stretches along BOTH shallow beds AND gradual dry banks (up to +1.05 m!),
                # tapering organically into meadow grass, while leaving ~40% of stretches grassy/silty with no systematic pattern!
                max_bank_haw = 0.55 + 0.55 * clip(sb_val + 0.15)
                if (is_submerged and water_depth < 2.20) or (0.0 < p_haw < max_bank_haw and od < 14.5):
                    # Gradually taper pebble density up the dry bank shoulder so transition into grass is seamless!
                    bank_taper = 1.0 if is_submerged else float(clip(1.0 - (p_haw / max(0.25, max_bank_haw)) ** 1.35))
                    cob_prob = (
                        0.175
                        + 0.145 * max(0.0, b_val)
                        + 0.165 * rif_val
                        + 0.165 * crk_val
                        + 0.135 * narrow_creek_w
                        + 0.145 * conf_val
                    ) * (1.25 if is_submerged else (1.15 * bank_taper)) * patch_gate * (1.0 - 0.28 * bw_val)
                    if not is_hero:
                        cob_prob *= 0.68

                    if rng.random() < cob_prob:
                        # Wildly varied irregular pebble patches (2 to 34 stones — never uniform clumps!)
                        n_st = int(rng.choice([2, 5, 9, 15, 23, 34], p=[0.20, 0.22, 0.22, 0.17, 0.12, 0.07]))
                        if not is_hero:
                            n_st = max(2, int(n_st * 0.72))
                        c_rad = math.radians(flow_yaw + float(rng.uniform(-42.0, 42.0)))
                        cos_f, sin_f = math.cos(c_rad), math.sin(c_rad)
                        spread_along = float(rng.uniform(0.9, 4.4))
                        spread_across = float(rng.uniform(0.55, 2.35))
                        for _ in range(n_st):
                            along = float(rng.normal(0.0, spread_along))
                            across = float(rng.normal(0.0, spread_across))
                            px = xm_f + along * cos_f - across * sin_f
                            py = ym_f + along * sin_f + across * cos_f
                            ph_m, _, _, pwz_m = sample_ground(px, py)
                            pp_haw = ph_m - pwz_m
                            if pp_haw > max_bank_haw or pp_haw < -2.25:
                                continue
                            # Randomly drop some stones higher up the bank so edge dissolves naturally into grass!
                            if pp_haw > 0.30 and rng.random() < (pp_haw / max(0.35, max_bank_haw)) * 0.55:
                                continue
                            sz_cm = float(rng.uniform(10.0, 38.0)) * (0.85 + 0.30 * rif_val + 0.24 * crk_val + 0.18 * narrow_creek_w)
                            if not cobble_poisson.try_insert(px, py, max(0.13, sz_cm * 0.0046)):
                                continue
                            mk = cobble_keys[int(rng.integers(0, len(cobble_keys)))]
                            tone = pick_stone_tone(pp_haw, rng, allow_warm=False)
                            add_instance(
                                f"Cobble_{mk}_{tone}", mk, px, py,
                                target_xy_cm=sz_cm, z_aspect=float(rng.uniform(0.38, 0.72)),
                                embed_frac=float(rng.uniform(0.38, 0.58)),
                                yaw_deg=flow_yaw + float(rng.uniform(-120.0, 120.0)), tilt_deg=17.0,
                                rng=rng,
                            )

                # --- 3. DRIFTWOOD, SUBMERGED BRANCHES & EXPOSED CUTBANK ROOTS ---
                if (0.0 <= p_haw < 0.75) or (is_submerged and water_depth < 0.45 and bw_val > 0.15):
                    wood_prob = (0.024 if is_hero else 0.009) * patch_gate * (0.6 + 0.7 * max(0.0, b_val) + 0.8 * bw_val)
                    if rng.random() < wood_prob and wood_poisson.try_insert(xm_f, ym_f, float(rng.uniform(6.0, 18.0))):
                        if rng.random() < 0.28 and hw_val >= 8.5:
                            tk = "Trunk_01" if rng.random() < 0.5 else "Trunk_02"
                            add_instance(
                                f"Driftwood_{tk}", tk, xm_f, ym_f,
                                target_xy_cm=float(rng.uniform(175.0, 335.0)),
                                z_aspect=float(rng.uniform(0.88, 1.22)), embed_frac=0.38,
                                yaw_deg=flow_yaw + float(rng.uniform(-38.0, 38.0)),
                                tilt_deg=7.0, rng=rng, align_slope=0.75,
                            )
                        else:
                            bk = branch_keys[int(rng.integers(0, len(branch_keys)))]
                            add_instance(
                                f"Branch_{bk}", bk, xm_f, ym_f,
                                target_xy_cm=float(rng.uniform(72.0, 162.0)),
                                z_aspect=float(rng.uniform(0.85, 1.15)), embed_frac=0.34,
                                yaw_deg=flow_yaw + float(rng.uniform(-70.0, 70.0)),
                                tilt_deg=9.0, rng=rng, align_slope=0.70,
                            )

                # Exposed undercut root stumps strictly on outer cutbanks / steeper banks
                if 0.15 < p_haw < 1.9 and (b_val < -0.08 or sl_val > 0.14) and not in_overlook_cone(xm_f, ym_f):
                    if rng.random() < (0.018 if is_hero else 0.006) * patch_gate and wood_poisson.try_insert(xm_f, ym_f, float(rng.uniform(10.0, 26.0))):
                        sk = ("Stump_2", "Stump_3", "Stump_6")[int(rng.integers(0, 3))]
                        to_w = math.degrees(math.atan2(-float(hydro["by"][j, i]), -float(hydro["bx"][j, i])))
                        add_instance(
                            f"RootStump_{sk}", sk, xm_f, ym_f,
                            target_xy_cm=float(rng.uniform(88.0, 162.0)),
                            z_aspect=float(rng.uniform(0.85, 1.15)), embed_frac=0.36,
                            yaw_deg=to_w + float(rng.uniform(-35.0, 35.0)),
                            tilt_deg=15.0, rng=rng, align_slope=0.60,
                        )

                # --- 4. RIPARIAN VEGETATION (Discontinuous Sedge Clumps, Ferns, Bank Shrubs) ---
                if in_overlook_cone(xm_f, ym_f):
                    continue

                # Sheltered sedge clumps at calm waterlines & silty backwaters (NEVER on fast bars!)
                if (-0.18 < p_haw < 0.55) and rif_val < 0.35 and sp_val < 0.72:
                    sedge_prob = (0.022 + 0.065 * bw_val) * (1.0 - 0.65 * rif_val) * patch_gate
                    if not is_hero:
                        sedge_prob *= 0.45
                    if rng.random() < sedge_prob and wood_poisson.try_insert(xm_f, ym_f, float(rng.uniform(3.5, 11.0))):
                        for _ in range(int(rng.integers(3, 10))):
                            px = xm_f + float(rng.normal(0.0, 1.45))
                            py = ym_f + float(rng.normal(0.0, 1.45))
                            ph_m, _, _, pwz_m = sample_ground(px, py)
                            if ph_m - pwz_m < -0.18 or ph_m - pwz_m > 0.65:
                                continue
                            mk = sedge_keys[int(rng.integers(0, len(sedge_keys)))]
                            add_instance(
                                f"Sedge_{mk}", mk, px, py,
                                target_xy_cm=float(rng.uniform(52.0, 96.0)),
                                z_aspect=float(rng.uniform(0.85, 1.28)), embed_frac=0.14,
                                yaw_deg=float(rng.uniform(-180.0, 180.0)), tilt_deg=9.0,
                                rng=rng, align_slope=0.30,
                            )

                # Moist bank ferns on shaded outer banks & rocky creeks
                if 0.25 < p_haw < 2.6 and sl_val < 0.55 and (b_val < 0.0 or crk_val > 0.15):
                    fern_prob = (0.010 + 0.028 * max(0.0, -b_val) + 0.045 * crk_val) * patch_gate
                    if not is_hero:
                        fern_prob *= 0.38
                    if rng.random() < fern_prob and wood_poisson.try_insert(xm_f, ym_f, float(rng.uniform(4.5, 13.0))):
                        for _ in range(int(rng.integers(2, 6))):
                            mk = fern_keys[int(rng.integers(0, len(fern_keys)))]
                            add_instance(
                                f"Fern_{mk}", mk, xm_f + float(rng.normal(0.0, 1.5)), ym_f + float(rng.normal(0.0, 1.5)),
                                target_xy_cm=float(rng.uniform(76.0, 134.0)),
                                z_aspect=float(rng.uniform(0.85, 1.18)), embed_frac=0.15,
                                yaw_deg=float(rng.uniform(-180.0, 180.0)), tilt_deg=10.0,
                                rng=rng, align_slope=0.35,
                            )

                # Rare intermittent bank shrubs back from waterline (open wading corridors preserved!)
                if 0.45 < p_haw < 3.2 and od > 5.0 and sl_val < 0.42 and patch_gate > 0.58:
                    if rng.random() < (0.008 if is_hero else 0.003) and wood_poisson.try_insert(xm_f, ym_f, float(rng.uniform(12.0, 28.0))):
                        mk = "Bush_A" if rng.random() < 0.55 else "Bush_D"
                        add_instance(
                            f"Shrub_{mk}", mk, xm_f, ym_f,
                            target_xy_cm=float(rng.uniform(165.0, 285.0)),
                            z_aspect=float(rng.uniform(0.82, 1.18)), embed_frac=0.14,
                            yaw_deg=float(rng.uniform(-180.0, 180.0)), tilt_deg=7.0,
                            rng=rng, align_slope=0.25,
                        )

    return tiles, boulder_wakes


def bake_atlases(
    bed: np.ndarray,
    depth: np.ndarray,
    hydro: Dict[str, np.ndarray],
    boulder_wakes: List[Tuple[float, float, float, float, float]],
    vistas_biomes_path: Path,
    out_dir: Path,
) -> Dict[str, str]:
    """Bake:
    1. 16-bit 4096x4096 `T_BigHoleWaterZ.png` (smooth planar water surface Z, zero staircase!)
    2. 8-bit RGBA `T_BigHoleRiverbed.png` (R=CorridorGate, G=WidePointBar, B=Coarseness/Silt, A=BankErosion)
    3. 8-bit RGBA `T_BigHoleWaterAux.png` (R=NormDepth/4.2m, G=RiffleEnergy, B=Foam&Wakes, A=SiltTurbidity)
    4. Updated `T_BigHoleBiomes.png` (clears dryland meadow grass strictly off wet channels & wide bars).
    """
    wet = hydro["wet"]
    out_d = hydro["out_dist"]
    hw = hydro["half_width"]
    speed = hydro["speed"]
    bend = hydro["bend_strength"]
    smooth_surf = hydro["nearest_surf"]
    haw = hydro["height_above_water"]
    slope = hydro["terrain_slope"]
    riffle = hydro["riffle"]
    backwater = hydro["backwater"]
    confluence = hydro["confluence"]
    creek = hydro["creek"]
    fine_n = hydro["fine_noise"]

    # --- 1. 16-bit T_BigHoleWaterZ.png (smooth water elevation in [780..2060m]) ---
    wz_norm = clip((smooth_surf - WATER_Z_MIN_M) / WATER_Z_RANGE_M)
    wz_img = np.zeros((4096, 4096), dtype=np.uint16)
    wz_img[:N, :N] = np.rint(wz_norm * 65535.0).astype(np.uint16)
    wz_path = out_dir / "T_BigHoleWaterZ.png"
    write_png16(wz_path, wz_img)

    # --- 2. T_BigHoleRiverbed.png (RGBA8) — NO circular brown halos! ---
    # R: broad smooth corridor presence (gates smooth bank & riverbed transition around ALL rivers/creeks)
    corridor_gate = ramp((28.0 - out_d) / 14.0)
    corridor_gate = ndi.gaussian_filter(clip(np.where(wet, 1.0, corridor_gate)).astype(np.float32), sigma=2.2)

    # G: natural river bank & point-bar shoulder width (broad gravel point bars on wide inner bends
    #    + soft organic bank shoulders on smoothed creeks so banks transition smoothly into meadow!)
    wide_bar = (
        ramp((hw - 10.5) / 7.5)
        * ramp((bend + 0.05) / 0.55)
        * ramp((0.18 - slope) / 0.14)
        * ramp((22.0 - out_d) / 14.0)
    )
    creek_shoulder = (
        0.38
        * ramp((0.20 - slope) / 0.14)
        * ramp((18.0 - out_d) / 12.0)
        * clip(0.55 + 0.45 * np.tanh(hydro["riffle_noise"] * 0.9 + fine_n * 0.6))
    )
    point_bar = ndi.gaussian_filter(clip(np.maximum(wide_bar, creek_shoulder)).astype(np.float32), sigma=2.0)

    # B: substrate coarseness (0 = dark organic river silt & mud, 0.45 = river sand/gravel, 1 = washed cobble)
    # Rich dark silt accumulates in slow streams, backwaters, calm margins, eddies, and deep pools!
    _, near_wet = ndi.distance_transform_edt(~wet, return_indices=True)
    near_speed = speed[near_wet[0], near_wet[1]]
    near_backwater = backwater[near_wet[0], near_wet[1]]
    near_creek = creek[near_wet[0], near_wet[1]]
    near_depth = np.where(wet, depth, 0.0)[near_wet[0], near_wet[1]]
    coarseness = (
        0.19
        + 0.48 * ramp((near_speed - 0.50) / 0.88)
        + 0.28 * near_creek
        - 0.42 * near_backwater
        - 0.22 * ramp((near_depth - 1.15) / 1.65)
        + 0.16 * np.tanh(fine_n)
    )
    coarseness = ndi.gaussian_filter(clip(coarseness).astype(np.float32), sigma=1.05)

    # A: bank erosion (steep outer cutbanks & rocky alpine creeks only)
    erosion = (
        ramp((14.0 - out_d) / 9.0)
        * ramp((slope - 0.14) / 0.20)
        * (0.50 + 0.50 * ramp(-bend) + 0.50 * near_creek)
    )
    erosion = ndi.gaussian_filter(clip(erosion).astype(np.float32), sigma=1.0)

    rb_img = np.zeros((4096, 4096, 4), dtype=np.uint8)
    for ch, arr in enumerate((corridor_gate, point_bar, coarseness, erosion)):
        rb_img[:N, :N, ch] = np.rint(clip(arr) * 255.0).astype(np.uint8)
    rb_path = out_dir / "T_BigHoleRiverbed.png"
    Image.fromarray(rb_img, mode="RGBA").save(rb_path)

    # --- 3. T_BigHoleWaterAux.png (RGBA8) ---
    # R: normalized depth (0..4.2 m for deepened Montana rivers!)
    norm_depth = clip(np.where(wet, depth, 0.0) / 4.2).astype(np.float32)
    norm_depth = ndi.gaussian_filter(norm_depth, sigma=0.65)

    # G: riffle energy
    rif_map = ndi.gaussian_filter(riffle, sigma=0.85)

    # B: selective foam (confluences + emergent boulder wakes)
    foam_map = clip(confluence * 0.85).astype(np.float32)
    for bx_m, by_m, rad_m, dx, dy in boulder_wakes:
        dmag = math.hypot(dx, dy)
        ux, uy = (dx / dmag, dy / dmag) if dmag > 0.01 else (1.0, 0.0)
        for step_k, val in ((0.0, 0.88), (0.85, 0.68), (1.7, 0.38), (2.6, 0.16)):
            wi = int(round((bx_m + ux * step_k * STEP * 0.55) / STEP + HALF))
            wj = int(round((by_m + uy * step_k * STEP * 0.55) / STEP + HALF))
            if 0 <= wi < N and 0 <= wj < N:
                foam_map[wj, wi] = max(foam_map[wj, wi], val)
    foam_map = ndi.gaussian_filter(foam_map, sigma=0.65)
    foam_map = clip(foam_map * np.where(ndi.maximum_filter(wet, 3), 1.0, 0.0))

    # A: organic silt turbidity (higher in slow backwaters, silty creeks & deep calm stretches!)
    turbidity = ndi.gaussian_filter(
        clip(backwater * 0.72 + 0.28 * ramp((0.55 - speed) / 0.40) * wet.astype(np.float32) + 0.14 * (1.0 - coarseness) * wet.astype(np.float32)),
        sigma=1.1,
    )

    wa_img = np.zeros((4096, 4096, 4), dtype=np.uint8)
    for ch, arr in enumerate((norm_depth, rif_map, foam_map, turbidity)):
        wa_img[:N, :N, ch] = np.rint(clip(arr) * 255.0).astype(np.uint8)
    wa_path = out_dir / "T_BigHoleWaterAux.png"
    Image.fromarray(wa_img, mode="RGBA").save(wa_path)

    # --- 4. Update T_BigHoleBiomes.png (clear meadow grass ONLY off actual wet water & wide bars) ---
    biomes = np.array(Image.open(vistas_biomes_path))
    local = biomes[:N, :N]
    # Use continuous haw & wide point_bar so narrow creeks keep natural meadow grass right to the bank!
    clear_mask = wet | ((point_bar > 0.22) & (haw < 0.85)) | ((haw < 0.12) & (corridor_gate > 0.4))
    clear_smooth = ndi.gaussian_filter(clear_mask.astype(np.float32), sigma=0.55)
    keep_grass = clip(1.0 - clear_smooth)
    keep_grass[wet] = 0.0
    local[:, :, 0] = np.rint(local[:, :, 0].astype(np.float32) * keep_grass).astype(np.uint8)
    local[:, :, 1] = np.rint(local[:, :, 1].astype(np.float32) * keep_grass).astype(np.uint8)
    biomes_path = out_dir / "T_BigHoleBiomes.png"
    Image.fromarray(biomes).save(biomes_path)

    return dict(
        water_z_hash=sha(wz_path),
        riverbed_hash=sha(rb_path),
        water_aux_hash=sha(wa_path),
        biomes_hash=sha(biomes_path),
    )


def write_updated_water_tiles(
    orig_records: np.ndarray,
    bed_new: np.ndarray,
    surf_new: np.ndarray,
    depth_new: np.ndarray,
    vx_new: np.ndarray,
    vy_new: np.ndarray,
    smooth_surf: np.ndarray,
    out_dir: Path,
) -> Tuple[str, List[Dict[str, object]]]:
    """Rebuild synchronized field.bin and ALL modified BigHole_<row>_<col>.bin meshes cleanly.

    Supports both deepened existing rivers AND newly smoothed/widened narrow creeks while
    preserving BigHole_Spring vertices & Vistas seam bit-for-bit!
    """
    # Identify vertices belonging exclusively to BigHole_Spring (present in Vistas/field.bin
    # but NOT in original Water/field.bin) so we preserve BigHole_Spring bit-for-bit!
    orig_water_rec = np.fromfile(ROOT / "Water/field.bin", RECORD)
    spring_only_mask = ~np.isin(orig_records["key"], orig_water_rec["key"])
    spring_only_rec = orig_records[spring_only_mask].copy()
    spring_only_grid = np.zeros((N, N), dtype=bool)
    spring_only_grid.flat[spring_only_rec["key"]] = True

    # Active main river/creek wet cells (excluding BigHole_Spring-only headwater cells)
    wet_main = (depth_new > 0.0) & (~spring_only_grid)
    cells = wet_main[:-1, :-1] | wet_main[1:, :-1] | wet_main[:-1, 1:] | wet_main[1:, 1:]
    used_main = np.zeros((N, N), dtype=bool)
    for dy in range(2):
        for dx in range(2):
            used_main[dy : dy + N - 1, dx : dx + N - 1] |= cells

    # Build complete synchronized record array for main river/creek meshes
    jm, im = np.nonzero(used_main)
    main_keys = (jm * N + im).astype("<u4")

    # Fill smooth water elevation on dry boundary corners adjacent to newly widened creek cells
    # so every water mesh edge tucks cleanly underneath the dry bank (depth <= -0.02 m)!
    z_m = np.where(np.isfinite(surf_new[jm, im]), surf_new[jm, im], smooth_surf[jm, im]).astype(np.float32)
    d_m = (z_m - bed_new[jm, im]).astype(np.float32)
    is_dry_rim = ~wet_main[jm, im]
    d_m = np.where(is_dry_rim, np.minimum(d_m, -0.02), np.maximum(d_m, 0.01)).astype(np.float32)
    z_m = np.where(is_dry_rim, bed_new[jm, im] + d_m, z_m).astype(np.float32)

    main_rec = np.empty(len(main_keys), dtype=RECORD)
    main_rec["key"] = main_keys
    main_rec["z"] = (z_m * 100.0).astype("<f4")
    main_rec["depth"] = (d_m * 100.0).astype("<f4")
    main_rec["flow"][:, 0] = np.rint(vx_new[jm, im] * 100.0).astype("<i2")
    main_rec["flow"][:, 1] = np.rint(vy_new[jm, im] * 100.0).astype("<i2")

    # Preserve exact original Vistas records inside protected zones (Confluence, Vistas, Spring seam)
    prot_grid = build_protection_mask(N, STEP, HALF)
    in_prot = prot_grid[jm, im]
    if in_prot.any():
        p_keys = main_keys[in_prot]
        orig_idx = np.searchsorted(orig_records["key"], p_keys)
        valid_orig = (orig_idx < len(orig_records)) & (orig_records["key"][np.minimum(orig_idx, len(orig_records) - 1)] == p_keys)
        p_pos = np.flatnonzero(in_prot)[valid_orig]
        main_rec[p_pos] = orig_records[orig_idx[valid_orig]]

    # Merge main_rec + spring_only_rec (disjoint by construction!) -> sorted field.bin
    if len(spring_only_rec):
        keep_sp = ~np.isin(spring_only_rec["key"], main_rec["key"])
        merged = np.concatenate((main_rec, spring_only_rec[keep_sp]))
    else:
        merged = main_rec
    merged.sort(order="key")
    field_path = out_dir / "field.bin"
    merged.tofile(field_path)

    # Rebuild 8x8 BigHole_<row>_<col>.bin meshes using exact NW-SE Landscape diagonal topology
    lookup = np.full((N, N), -1, dtype=np.int32)
    lookup[jm, im] = np.arange(len(jm), dtype=np.int32)
    water_meta = json.loads((ROOT / "Water/water.json").read_text())
    existing_tiles = {t["name"]: t for t in water_meta["tiles"]}
    modified_tiles: List[Dict[str, object]] = []
    stride = (N - 1) // 8  # 508

    for row in range(8):
        for col in range(8):
            name = f"BigHole_{row}_{col}"
            if name not in existing_tiles:
                continue
            y0, x0 = row * stride, col * stride
            b, a = np.nonzero(cells[y0 : y0 + stride, x0 : x0 + stride])
            if not len(a):
                continue
            idx = lookup[b[:, None] + y0 + [0, 0, 1, 1], a[:, None] + x0 + [0, 1, 0, 1]]
            ids, local = np.unique(idx.ravel(), return_inverse=True)
            assert ids[0] >= 0, f"Unbound vertex in {name}"
            tri = local.reshape(-1, 4)[:, [0, 3, 1, 0, 2, 3]].astype("<i4")
            payload = main_rec[ids].tobytes() + tri.tobytes()
            src_bin = ROOT / "Water" / f"{name}.bin"
            if src_bin.exists() and src_bin.read_bytes() == payload:
                continue
            dst_bin = out_dir / f"{name}.bin"
            dst_bin.write_bytes(payload)
            origin = existing_tiles[name]["origin"]
            modified_tiles.append(dict(
                name=name,
                vertices=int(len(ids)),
                faces=int(2 * len(a)),
                origin=origin,
                bin_hash=sha(dst_bin),
            ))

    return sha(field_path), modified_tiles


def find_modified_landscape_proxies(dz_steps: np.ndarray) -> List[str]:
    """List LandscapeStreamingProxy_<x>_<y>_0 labels whose heightmap changed."""
    proxies = []
    stride = (N - 1) // 16  # 254
    for py in range(16):
        j0, j1 = py * stride, (py + 1) * stride + 1
        for px in range(16):
            i0, i1 = px * stride, (px + 1) * stride + 1
            if dz_steps[j0:j1, i0:i1].any():
                proxies.append(f"LandscapeStreamingProxy_{px}_{py}_0")
    return proxies


def build(showcase_only: bool = False) -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    orig_merged = np.fromfile(VISTAS / "merged.r16", "<u2").reshape(N, N)
    orig_uplift = np.fromfile(VISTAS / "uplift.r16", "<u2").reshape(N, N)
    orig_records = np.fromfile(VISTAS / "field.bin", RECORD)
    relief_info = json.loads((ROOT / "Highlands/relief.json").read_text())

    bed = orig_merged.astype(np.float32) * DZ
    depth = np.full((N, N), -1.0, dtype=np.float32)
    surf = np.full((N, N), np.nan, dtype=np.float32)
    vx = np.zeros((N, N), dtype=np.float32)
    vy = np.zeros((N, N), dtype=np.float32)
    depth.flat[orig_records["key"]] = orig_records["depth"] * 0.01
    surf.flat[orig_records["key"]] = orig_records["z"] * 0.01
    vx.flat[orig_records["key"]] = orig_records["flow"][:, 0] * 0.01
    vy.flat[orig_records["key"]] = orig_records["flow"][:, 1] * 0.01

    existing_outcrops = np.zeros((N, N), dtype=bool)
    for groups in relief_info["blocks"].values():
        for rows in groups.values():
            for row in rows:
                ii = max(0, min(N - 1, int(round(row[0] / 100.0 / STEP + HALF))))
                jj = max(0, min(N - 1, int(round(row[1] / 100.0 / STEP + HALF))))
                existing_outcrops[max(0, jj - 1) : jj + 2, max(0, ii - 1) : ii + 2] = True

    hydro = compute_hydrology(bed, surf, depth, vx, vy, STEP)
    prot = build_protection_mask(N, STEP, HALF)
    vec_dist, vec_perm = compute_vector_stream_distance(hydro["wet"], STEP, HALF)

    active_mask = None
    if showcase_only:
        axis_m = (np.arange(N, dtype=np.float32) - HALF) * STEP
        xm_g, ym_g = axis_m[None, :], axis_m[:, None]
        active_mask = np.zeros((N, N), dtype=bool)
        for x0, x1, y0, y1 in SHOWCASE_BOXES_M:
            active_mask |= (xm_g >= x0) & (xm_g <= x1) & (ym_g >= y0) & (ym_g <= y1)

    dz_steps, bed_new, surf_new, depth_new, vx_new, vy_new = sculpt_riverbed(
        bed, surf, depth, vx, vy, hydro, prot,
        active_mask=active_mask, vec_dist=vec_dist, vec_perm=vec_perm,
    )

    new_merged_i32 = orig_merged.astype(np.int32) + dz_steps
    new_uplift_i32 = orig_uplift.astype(np.int32) + dz_steps
    assert new_merged_i32.min() >= 0 and new_merged_i32.max() <= 65535, "Merged R16 overflow"
    assert new_uplift_i32.min() >= 0 and new_uplift_i32.max() <= 65535, "Uplift R16 overflow"
    ci, cj = CONFLUENCE_VERTEX
    assert not dz_steps[cj - 2 : cj + 3, ci - 2 : ci + 3].any(), "Confluence test vertex modified!"

    new_merged_i32.astype("<u2").tofile(OUT / "merged.r16")
    new_uplift_i32.astype("<u2").tofile(OUT / "uplift.r16")

    hydro_final = compute_hydrology(bed_new, surf_new, depth_new, vx_new, vy_new, STEP)
    detail_tiles, boulder_wakes = generate_river_details(
        bed_new, surf_new, depth_new, vx_new, vy_new, hydro_final, existing_outcrops, showcase_only=showcase_only
    )
    atlas_hashes = bake_atlases(bed_new, depth_new, hydro_final, boulder_wakes, VISTAS / "T_BigHoleBiomes.png", OUT)
    field_hash, modified_water_tiles = write_updated_water_tiles(
        orig_records, bed_new, surf_new, depth_new, vx_new, vy_new, hydro_final["nearest_surf"], OUT
    )
    modified_proxies = find_modified_landscape_proxies(dz_steps)

    (OUT / "river_details.json").write_text(json.dumps(detail_tiles))

    wet_final = depth_new > 0
    hw_final = hydro_final["half_width"]
    in_d_final = hydro_final["in_dist"]
    depth_stats = {}
    for mask_tier, lbl in (
        (wet_final & (hw_final <= 10.5), "creek"),
        (wet_final & (hw_final > 10.5) & (hw_final <= 18.0) & (in_d_final > STEP * 1.05), "tributary_channel"),
        (wet_final & (hw_final > 18.0) & (in_d_final > STEP * 1.05), "main_river_channel"),
    ):
        if mask_tier.any():
            depth_stats[lbl] = [round(float(v), 2) for v in np.percentile(depth_new[mask_tier], [10, 50, 90, 100])]

    total_instances = sum(len(rows) for grp in detail_tiles.values() for rows in grp.values())
    bucket_counts: Dict[str, int] = {}
    for grp in detail_tiles.values():
        for bk, rows in grp.items():
            prefix = bk.split("_")[0]
            bucket_counts[prefix] = bucket_counts.get(prefix, 0) + len(rows)

    manifest = dict(
        mode="showcase" if showcase_only else "full",
        n=N,
        step_cm=STEP * 100.0,
        sculpted_vertices=int((dz_steps != 0).sum()),
        max_raise_m=round(float(dz_steps.max() * DZ), 3),
        max_deepen_m=round(float(-dz_steps.min() * DZ), 3),
        depth_p10_p50_p90_max_m=depth_stats,
        modified_proxies=modified_proxies,
        modified_water_tiles=modified_water_tiles,
        detail_tile_count=len(detail_tiles),
        total_instances=total_instances,
        bucket_counts=bucket_counts,
        boulder_wakes=len(boulder_wakes),
        merged_hash=sha(OUT / "merged.r16"),
        uplift_hash=sha(OUT / "uplift.r16"),
        field_hash=field_hash,
        details_hash=sha(OUT / "river_details.json"),
        **atlas_hashes,
    )
    (OUT / "rivers.json").write_text(json.dumps(manifest, indent=2))
    print(json.dumps({k: v for k, v in manifest.items() if k not in ("modified_proxies", "modified_water_tiles")}, indent=2))
    print(f"Modified proxies: {len(modified_proxies)}, modified water tiles: {len(modified_water_tiles)}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--showcase", action="store_true", help="Sculpt and detail showcase reaches only")
    args = parser.parse_args()
    build(showcase_only=args.showcase)
